#include "inspector_dock.hpp"

#include <cstddef>
#include <optional>

#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QString>
#include <QVBoxLayout>
#include <QWidget>

#include <crosssection/profile.hpp>
#include <units/quantity.hpp>
#include <vprofile/profile.hpp>

namespace qt_app {
namespace {

using mp_units::one;
using mp_units::angular::radian;
using mp_units::si::metre;

double toMetres(units::Length v) noexcept {
    return (v / (1.0 * metre)).numerical_value_in(one);
}

double stationMetres(units::Station s) noexcept {
    return (s.quantity_from(units::origin::station) / (1.0 * metre)).numerical_value_in(one);
}

double elevMetres(units::Elevation z) noexcept {
    return (z.quantity_from(units::origin::elevation) / (1.0 * metre)).numerical_value_in(one);
}

double toInvMetres(units::Curvature k) noexcept {
    return (k / (radian / metre)).numerical_value_in(one);
}

double toPercent(units::CrossSlope q) noexcept {
    return q.numerical_value_in(one) * 100.0;
}

QString kindLabel(fit2d::SegmentKind kind) {
    if (kind == fit2d::SegmentKind::Clothoid) return QStringLiteral("Clothoid");
    if (kind == fit2d::SegmentKind::Arc) return QStringLiteral("Arc");
    return QStringLiteral("Line");
}
int comboIndexForSpec(const crosssection::CrossSectionSpec* spec) noexcept {
    if (spec == nullptr) return 0;
    if (spec->leftBands.size() == 3) return 2;
    if (spec->leftBands.size() == 4) return 3;
    return 1;
}

std::optional<crosssection::CrossSectionSpec> specForComboIndex(int idx) {
    if (idx == 1) {
        return crosssection::makeTemplate(
            crosssection::CrossSectionTemplate::RuralSingleCarriageway);
    }
    if (idx == 2) {
        return crosssection::makeTemplate(
            crosssection::CrossSectionTemplate::UrbanTwoLane);
    }
    if (idx == 3) {
        return crosssection::makeTemplate(
            crosssection::CrossSectionTemplate::DividedFourLane);
    }
    return std::nullopt;
}

} // namespace
InspectorDock::InspectorDock(app::Project& project, QWidget* parent)
    : QDockWidget(QStringLiteral("Inspector"), parent), project_(project)
{
    setObjectName(QStringLiteral("InspectorDock"));

    auto* body = new QWidget(this);
    auto* root = new QVBoxLayout(body);
    headerLabel_ = new QLabel(QStringLiteral("No corridor selected"), body);
    root->addWidget(headerLabel_);

    auto* xsecForm = new QFormLayout();
    xsecCombo_ = new QComboBox(body);
    xsecCombo_->addItems({
        QStringLiteral("None (2D only)"),
        QStringLiteral("Rural Single (RQ 11)"),
        QStringLiteral("Urban Two-Lane (RASt)"),
        QStringLiteral("Divided Four-Lane (RQ 21)")
    });
    xsecForm->addRow(QStringLiteral("Cross-Section"), xsecCombo_);
    root->addLayout(xsecForm);

    slopePanel_ = new QWidget(body);
    auto* slopeLayout = new QVBoxLayout(slopePanel_);
    slopeList_ = new QListWidget(slopePanel_);
    slopeList_->setMaximumHeight(96);
    slopeLayout->addWidget(slopeList_);

    auto* slopeForm = new QFormLayout();
    slopeStationSpin_ = new QDoubleSpinBox(slopePanel_);
    slopeStationSpin_->setRange(0.0, 50000.0);
    slopeStationSpin_->setSuffix(QStringLiteral(" m"));
    slopeLeftSpin_ = new QDoubleSpinBox(slopePanel_);
    slopeLeftSpin_->setRange(-15.0, 15.0);
    slopeLeftSpin_->setSingleStep(0.5);
    slopeLeftSpin_->setValue(-2.5);
    slopeLeftSpin_->setSuffix(QStringLiteral(" %"));
    slopeRightSpin_ = new QDoubleSpinBox(slopePanel_);
    slopeRightSpin_->setRange(-15.0, 15.0);
    slopeRightSpin_->setSingleStep(0.5);
    slopeRightSpin_->setValue(-2.5);
    slopeRightSpin_->setSuffix(QStringLiteral(" %"));
    slopeForm->addRow(QStringLiteral("Station s"), slopeStationSpin_);
    slopeForm->addRow(QStringLiteral("Left q"), slopeLeftSpin_);
    slopeForm->addRow(QStringLiteral("Right q"), slopeRightSpin_);
    slopeLayout->addLayout(slopeForm);

    auto* slopeBtns = new QHBoxLayout();
    auto* autoBankBtn = new QPushButton(QStringLiteral("Compute Banking"), slopePanel_);
    auto* setKeyBtn = new QPushButton(QStringLiteral("Set Key"), slopePanel_);
    auto* delKeyBtn = new QPushButton(QStringLiteral("Remove"), slopePanel_);
    slopeBtns->addWidget(autoBankBtn);
    slopeBtns->addWidget(setKeyBtn);
    slopeBtns->addWidget(delKeyBtn);
    slopeLayout->addLayout(slopeBtns);
    root->addWidget(slopePanel_);
    vprofilePanel_ = new QWidget(body);
    auto* vpLayout = new QVBoxLayout(vprofilePanel_);
    vpLayout->addWidget(new QLabel(QStringLiteral("Vertical Profile (PVIs / Höhenplan)"), vprofilePanel_));
    vprofileList_ = new QListWidget(vprofilePanel_);
    vprofileList_->setMaximumHeight(96);
    vpLayout->addWidget(vprofileList_);

    auto* vpForm = new QFormLayout();
    pviStationSpin_ = new QDoubleSpinBox(vprofilePanel_);
    pviStationSpin_->setRange(0.0, 50000.0);
    pviStationSpin_->setSuffix(QStringLiteral(" m"));
    pviElevSpin_ = new QDoubleSpinBox(vprofilePanel_);
    pviElevSpin_->setRange(-500.0, 5000.0);
    pviElevSpin_->setSingleStep(0.5);
    pviElevSpin_->setSuffix(QStringLiteral(" m"));
    pviRadiusSpin_ = new QDoubleSpinBox(vprofilePanel_);
    pviRadiusSpin_->setRange(0.0, 50000.0);
    pviRadiusSpin_->setSingleStep(250.0);
    pviRadiusSpin_->setValue(2000.0);
    pviRadiusSpin_->setSuffix(QStringLiteral(" m"));
    vpForm->addRow(QStringLiteral("PVI Station"), pviStationSpin_);
    vpForm->addRow(QStringLiteral("Elevation z"), pviElevSpin_);
    vpForm->addRow(QStringLiteral("Radius H"), pviRadiusSpin_);
    vpLayout->addLayout(vpForm);

    auto* vpBtns = new QHBoxLayout();
    auto* setPviBtn = new QPushButton(QStringLiteral("Set PVI"), vprofilePanel_);
    auto* delPviBtn = new QPushButton(QStringLiteral("Remove PVI"), vprofilePanel_);
    vpBtns->addWidget(setPviBtn);
    vpBtns->addWidget(delPviBtn);
    vpLayout->addLayout(vpBtns);
    root->addWidget(vprofilePanel_);
    piPanel_ = new QWidget(body);
    auto* piForm = new QFormLayout(piPanel_);
    piRadiusSpin_ = new QDoubleSpinBox(piPanel_);
    piRadiusSpin_->setRange(5.0, 5000.0);
    piRadiusSpin_->setSuffix(QStringLiteral(" m"));
    piClothoidSpin_ = new QDoubleSpinBox(piPanel_);
    piClothoidSpin_->setRange(0.0, 2000.0);
    piClothoidSpin_->setSuffix(QStringLiteral(" m"));
    auto* promotePiBtn = new QPushButton(QStringLiteral("Promote PI -> Elements"), piPanel_);
    piForm->addRow(QStringLiteral("PI Radius (R)"), piRadiusSpin_);
    piForm->addRow(QStringLiteral("Clothoid (A)"), piClothoidSpin_);
    piForm->addRow(promotePiBtn);
    root->addWidget(piPanel_);

    elemPanel_ = new QWidget(body);
    auto* elemLayout = new QVBoxLayout(elemPanel_);
    elemList_ = new QListWidget(elemPanel_);
    elemLayout->addWidget(elemList_);

    auto* appendForm = new QFormLayout();
    appendKindCombo_ = new QComboBox(elemPanel_);
    appendKindCombo_->addItems({
        QStringLiteral("Line"),
        QStringLiteral("Arc"),
        QStringLiteral("Clothoid")
    });
    appendLenSpin_ = new QDoubleSpinBox(elemPanel_);
    appendLenSpin_->setRange(0.1, 5000.0);
    appendLenSpin_->setValue(30.0);
    appendLenSpin_->setSuffix(QStringLiteral(" m"));
    appendStartKSpin_ = new QDoubleSpinBox(elemPanel_);
    appendStartKSpin_->setDecimals(5);
    appendStartKSpin_->setRange(-1.0, 1.0);
    appendStartKSpin_->setSingleStep(0.001);
    appendStartKSpin_->setSuffix(QStringLiteral(" rad/m"));
    appendEndKSpin_ = new QDoubleSpinBox(elemPanel_);
    appendEndKSpin_->setDecimals(5);
    appendEndKSpin_->setRange(-1.0, 1.0);
    appendEndKSpin_->setSingleStep(0.001);
    appendEndKSpin_->setSuffix(QStringLiteral(" rad/m"));
    auto* appendBtn = new QPushButton(QStringLiteral("Append Element"), elemPanel_);
    appendForm->addRow(QStringLiteral("Type"), appendKindCombo_);
    appendForm->addRow(QStringLiteral("Length"), appendLenSpin_);
    appendForm->addRow(QStringLiteral("Start k0"), appendStartKSpin_);
    appendForm->addRow(QStringLiteral("End k1"), appendEndKSpin_);
    appendForm->addRow(appendBtn);
    elemLayout->addLayout(appendForm);
    auto* splitRow = new QHBoxLayout();
    splitOffsetSpin_ = new QDoubleSpinBox(elemPanel_);
    splitOffsetSpin_->setRange(0.1, 5000.0);
    splitOffsetSpin_->setValue(10.0);
    splitOffsetSpin_->setSuffix(QStringLiteral(" m"));
    auto* splitBtn = new QPushButton(QStringLiteral("Split Element"), elemPanel_);
    splitRow->addWidget(splitOffsetSpin_);
    splitRow->addWidget(splitBtn);
    elemLayout->addLayout(splitRow);

    auto* mergeRow = new QHBoxLayout();
    mergeTargetSpin_ = new QSpinBox(elemPanel_);
    mergeTargetSpin_->setMinimum(1);
    mergeTargetSpin_->setPrefix(QStringLiteral("With #"));
    auto* mergeBtn = new QPushButton(QStringLiteral("Merge G2"), elemPanel_);
    mergeRow->addWidget(mergeTargetSpin_);
    mergeRow->addWidget(mergeBtn);
    elemLayout->addLayout(mergeRow);

    root->addWidget(elemPanel_);
    root->addStretch(1);
    setWidget(body);
    connect(xsecCombo_, &QComboBox::currentIndexChanged, this, [this](int idx) {
        if (activeCorridor_ == 0) return;
        if (project_.setCorridorCrossSection(activeCorridor_, specForComboIndex(idx))) {
            refresh();
            emit projectModified();
        }
    });
    connect(slopeList_, &QListWidget::currentRowChanged, this, [this](int row) {
        if (row < 0 || activeCorridor_ == 0) return;
        const auto spec = project_.document().crossSectionFor(activeCorridor_);
        if (!spec || static_cast<std::size_t>(row) >= spec->slopeKeys.size()) return;
        const auto& k = spec->slopeKeys[static_cast<std::size_t>(row)];
        const QSignalBlocker bS(slopeStationSpin_);
        const QSignalBlocker bL(slopeLeftSpin_);
        const QSignalBlocker bR(slopeRightSpin_);
        slopeStationSpin_->setValue(stationMetres(k.station));
        slopeLeftSpin_->setValue(toPercent(k.leftSlope));
        slopeRightSpin_->setValue(toPercent(k.rightSlope));
    });
    connect(autoBankBtn, &QPushButton::clicked, this, [this] {
        if (activeCorridor_ != 0 && project_.computeCorridorBanking(activeCorridor_)) {
            refresh();
            emit projectModified();
        }
    });
    connect(setKeyBtn, &QPushButton::clicked, this, [this] {
        if (activeCorridor_ == 0) return;
        const crosssection::CrossSlopeKey key{
            units::origin::station + slopeStationSpin_->value() * metre,
            (slopeLeftSpin_->value() * 0.01) * one,
            (slopeRightSpin_->value() * 0.01) * one
        };
        if (project_.upsertCorridorSlopeKey(activeCorridor_, key)) {
            refresh();
            emit projectModified();
        }
    });
    connect(delKeyBtn, &QPushButton::clicked, this, [this] {
        const int row = slopeList_->currentRow();
        if (activeCorridor_ == 0 || row < 0) return;
        if (project_.removeCorridorSlopeKey(activeCorridor_, static_cast<std::size_t>(row))) {
            refresh();
            emit projectModified();
        }
    });
    connect(vprofileList_, &QListWidget::currentRowChanged, this, [this](int row) {
        if (row < 0 || activeCorridor_ == 0) return;
        const auto vp = project_.document().verticalProfileFor(activeCorridor_);
        if (!vp || static_cast<std::size_t>(row) >= vp->vertices.size()) return;
        const auto& v = vp->vertices[static_cast<std::size_t>(row)];
        const QSignalBlocker bS(pviStationSpin_);
        const QSignalBlocker bZ(pviElevSpin_);
        const QSignalBlocker bH(pviRadiusSpin_);
        pviStationSpin_->setValue(stationMetres(v.station));
        pviElevSpin_->setValue(elevMetres(v.elevation));
        pviRadiusSpin_->setValue(toMetres(v.radius));
    });
    connect(setPviBtn, &QPushButton::clicked, this, [this] {
        if (activeCorridor_ == 0) return;
        const vprofile::VerticalVertex pvi{
            units::origin::station + pviStationSpin_->value() * metre,
            units::origin::elevation + pviElevSpin_->value() * metre,
            pviRadiusSpin_->value() * metre
        };
        if (project_.upsertCorridorVerticalVertex(activeCorridor_, pvi)) {
            refresh();
            emit projectModified();
        }
    });
    connect(delPviBtn, &QPushButton::clicked, this, [this] {
        const int row = vprofileList_->currentRow();
        if (activeCorridor_ == 0 || row < 0) return;
        if (project_.removeCorridorVerticalVertex(activeCorridor_, static_cast<std::size_t>(row))) {
            refresh();
            emit projectModified();
        }
    });
    connect(piRadiusSpin_, &QDoubleSpinBox::valueChanged, this, [this](double val) {
        if (project_.session().setSelectedRadius(val * metre)) {
            emit projectModified();
        }
    });
    connect(piClothoidSpin_, &QDoubleSpinBox::valueChanged, this, [this](double val) {
        if (project_.session().setSelectedParameter(val * metre)) {
            emit projectModified();
        }
    });
    connect(promotePiBtn, &QPushButton::clicked, this, [this] {
        if (activeCorridor_ != 0 && project_.promotePiCorridorToElements(activeCorridor_)) {
            refresh();
            emit projectModified();
        }
    });
    connect(appendBtn, &QPushButton::clicked, this, [this] {
        if (activeCorridor_ == 0) return;
        const int idx = appendKindCombo_->currentIndex();
        const auto kind =
            (idx == 2) ? fit2d::SegmentKind::Clothoid :
            (idx == 1) ? fit2d::SegmentKind::Arc : fit2d::SegmentKind::Line;
        const double k0 = (kind == fit2d::SegmentKind::Line) ? 0.0 : appendStartKSpin_->value();
        const double k1 =
            (kind == fit2d::SegmentKind::Line) ? 0.0 :
            (kind == fit2d::SegmentKind::Arc) ? k0 : appendEndKSpin_->value();
        const fit2d::ElementSpec spec{
            kind,
            appendLenSpin_->value() * metre,
            k0 * (radian / metre),
            k1 * (radian / metre)
        };
        if (project_.appendElementToChain(activeCorridor_, spec)) {
            refresh();
            emit projectModified();
        }
    });
    connect(splitBtn, &QPushButton::clicked, this, [this] {
        const int row = elemList_->currentRow();
        if (activeCorridor_ == 0 || row < 0) return;
        const auto nextId = project_.splitElementChain(
            activeCorridor_,
            static_cast<std::size_t>(row),
            splitOffsetSpin_->value() * metre);
        if (nextId.has_value()) {
            refresh();
            emit projectModified();
        }
    });
    connect(mergeBtn, &QPushButton::clicked, this, [this] {
        if (activeCorridor_ == 0) return;
        const auto target = static_cast<doc::CorridorId>(mergeTargetSpin_->value());
        const auto res = project_.mergeElementChains(activeCorridor_, target);
        if (res.status == fit2d::BridgeStatus::Connected) {
            refresh();
            emit projectModified();
        }
    });

    refresh();
}
void InspectorDock::setActiveCorridor(doc::CorridorId corridorId) {
    activeCorridor_ = corridorId;
    refresh();
}

void InspectorDock::refresh() {
    if (const auto sel = project_.session().selection(); sel && sel->corridorId != 0) {
        activeCorridor_ = sel->corridorId;
    }

    const auto snap = project_.snapshots().load();
    const auto state = (snap && activeCorridor_ != 0) ? snap->find(activeCorridor_) : nullptr;
    if (!state) {
        headerLabel_->setText(QStringLiteral("No corridor selected"));
        xsecCombo_->setEnabled(false);
        slopePanel_->setVisible(false);
        vprofilePanel_->setVisible(false);
        piPanel_->setVisible(false);
        elemPanel_->setVisible(false);
        return;
    }

    xsecCombo_->setEnabled(true);
    {
        const QSignalBlocker blockXsec(xsecCombo_);
        xsecCombo_->setCurrentIndex(comboIndexForSpec(state->crossSection.get()));
    }

    slopePanel_->setVisible(state->crossSection != nullptr);
    if (state->crossSection != nullptr) {
        const QSignalBlocker blockList(slopeList_);
        const int prevKeyRow = slopeList_->currentRow();
        slopeList_->clear();
        for (const auto& k : state->crossSection->slopeKeys) {
            slopeList_->addItem(
                QStringLiteral("s=%1 m | L=%2% | R=%3%")
                    .arg(stationMetres(k.station), 0, 'f', 2)
                    .arg(toPercent(k.leftSlope), 0, 'f', 2)
                    .arg(toPercent(k.rightSlope), 0, 'f', 2));
        }
        if (prevKeyRow >= 0 && prevKeyRow < slopeList_->count()) {
            slopeList_->setCurrentRow(prevKeyRow);
        }
    }

    vprofilePanel_->setVisible(true);
    {
        const QSignalBlocker blockVp(vprofileList_);
        const int prevVpRow = vprofileList_->currentRow();
        vprofileList_->clear();
        if (state->verticalProfile != nullptr) {
            for (const auto& v : state->verticalProfile->vertices) {
                vprofileList_->addItem(
                    QStringLiteral("s=%1 m | z=%2 m | H=%3 m")
                        .arg(stationMetres(v.station), 0, 'f', 2)
                        .arg(elevMetres(v.elevation), 0, 'f', 2)
                        .arg(toMetres(v.radius), 0, 'f', 0));
            }
        }
        if (prevVpRow >= 0 && prevVpRow < vprofileList_->count()) {
            vprofileList_->setCurrentRow(prevVpRow);
        }
    }

    if (state->elementChain != nullptr) {
        headerLabel_->setText(QStringLiteral("Corridor #%1 [Elements]").arg(state->id));
        piPanel_->setVisible(false);
        elemPanel_->setVisible(true);

        const int prevRow = elemList_->currentRow();
        elemList_->clear();
        const auto& specs = state->elementChain->specs;
        for (std::size_t i = 0; i != specs.size(); ++i) {
            QString rowText = QStringLiteral("#%1 %2 | %3 m | k=[%4, %5]")
                .arg(i)
                .arg(kindLabel(specs[i].kind))
                .arg(toMetres(specs[i].length), 0, 'f', 2)
                .arg(toInvMetres(specs[i].startCurvature), 0, 'f', 4)
                .arg(toInvMetres(specs[i].endCurvature), 0, 'f', 4);
            if (i < state->seams.size()) {
                rowText += (state->seams[i] == doc::SeamContinuity::G2)
                    ? QStringLiteral(" -> G2")
                    : QStringLiteral(" -> G1");
            }
            elemList_->addItem(rowText);
        }
        if (prevRow >= 0 && prevRow < elemList_->count()) {
            elemList_->setCurrentRow(prevRow);
        } else if (elemList_->count() > 0) {
            elemList_->setCurrentRow(0);
        }
        return;
    }

    headerLabel_->setText(QStringLiteral("Corridor #%1 [PI]").arg(state->id));
    piPanel_->setVisible(true);
    elemPanel_->setVisible(false);

    if (const auto sel = project_.session().selection(); sel && sel->vertexId) {
        if (const auto v = project_.document().findVertex(sel->corridorId, *sel->vertexId)) {
            const QSignalBlocker blockR(piRadiusSpin_);
            const QSignalBlocker blockA(piClothoidSpin_);
            piRadiusSpin_->setValue(toMetres(v->radius));
            piClothoidSpin_->setValue(toMetres(v->parameter));
        }
    }
}

} // namespace qt_app
