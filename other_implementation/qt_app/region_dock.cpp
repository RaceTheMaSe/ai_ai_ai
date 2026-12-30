#include "region_dock.hpp"

#include <algorithm>

#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QString>
#include <QVBoxLayout>
#include <QWidget>

#include <units/quantity.hpp>

namespace qt_app {
namespace {

using mp_units::one;
using mp_units::si::metre;

double stationM(units::Station s) noexcept {
    return (s.quantity_from(units::origin::station) / (1.0 * metre)).numerical_value_in(one);
}

double lengthM(units::Length v) noexcept {
    return (v / (1.0 * metre)).numerical_value_in(one);
}

crosssection::SurfaceMaterial materialFromIndex(int idx) noexcept {
    if (idx == 1) return crosssection::SurfaceMaterial::Concrete;
    if (idx == 2) return crosssection::SurfaceMaterial::Cobblestone;
    if (idx == 3) return crosssection::SurfaceMaterial::Gravel;
    return crosssection::SurfaceMaterial::Asphalt;
}

} // namespace
RegionDock::RegionDock(QWidget* parent)
    : QDockWidget(QStringLiteral("Region (s, t)"), parent)
{
    setObjectName(QStringLiteral("RegionDock"));

    auto* body = new QWidget(this);
    auto* root = new QVBoxLayout(body);

    auto* spanForm = new QFormLayout();
    sStartSpin_ = new QDoubleSpinBox(body);
    sStartSpin_->setRange(0.0, 50000.0);
    sStartSpin_->setSuffix(QStringLiteral(" m"));
    sEndSpin_ = new QDoubleSpinBox(body);
    sEndSpin_->setRange(0.0, 50000.0);
    sEndSpin_->setValue(40.0);
    sEndSpin_->setSuffix(QStringLiteral(" m"));
    modeCombo_ = new QComboBox(body);
    modeCombo_->addItems({
        QStringLiteral("Full width"),
        QStringLiteral("Lane range"),
        QStringLiteral("Offset range (t)")
    });
    spanForm->addRow(QStringLiteral("s start"), sStartSpin_);
    spanForm->addRow(QStringLiteral("s end"), sEndSpin_);
    spanForm->addRow(QStringLiteral("Lateral mode"), modeCombo_);
    root->addLayout(spanForm);

    laneBox_ = new QWidget(body);
    auto* laneForm = new QFormLayout(laneBox_);
    sideCombo_ = new QComboBox(laneBox_);
    sideCombo_->addItems({
        QStringLiteral("Left (+t)"),
        QStringLiteral("Right (-t)")
    });
    firstBandSpin_ = new QSpinBox(laneBox_);
    firstBandSpin_->setRange(0, 16);
    lastBandSpin_ = new QSpinBox(laneBox_);
    lastBandSpin_->setRange(0, 16);
    laneForm->addRow(QStringLiteral("Side"), sideCombo_);
    laneForm->addRow(QStringLiteral("First band"), firstBandSpin_);
    laneForm->addRow(QStringLiteral("Last band"), lastBandSpin_);
    root->addWidget(laneBox_);

    offsetBox_ = new QWidget(body);
    auto* offsetForm = new QFormLayout(offsetBox_);
    tMinSpin_ = new QDoubleSpinBox(offsetBox_);
    tMinSpin_->setRange(-50.0, 50.0);
    tMinSpin_->setSingleStep(0.25);
    tMinSpin_->setValue(0.0);
    tMinSpin_->setSuffix(QStringLiteral(" m"));
    tMaxSpin_ = new QDoubleSpinBox(offsetBox_);
    tMaxSpin_->setRange(-50.0, 50.0);
    tMaxSpin_->setSingleStep(0.25);
    tMaxSpin_->setValue(3.5);
    tMaxSpin_->setSuffix(QStringLiteral(" m"));
    offsetForm->addRow(QStringLiteral("t min"), tMinSpin_);
    offsetForm->addRow(QStringLiteral("t max"), tMaxSpin_);
    root->addWidget(offsetBox_);

    laneBox_->setVisible(false);
    offsetBox_->setVisible(false);
    auto* matForm = new QFormLayout();
    materialCombo_ = new QComboBox(body);
    materialCombo_->addItems({
        QStringLiteral("Asphalt"),
        QStringLiteral("Concrete"),
        QStringLiteral("Cobblestone"),
        QStringLiteral("Gravel")
    });
    matForm->addRow(QStringLiteral("Material"), materialCombo_);
    root->addLayout(matForm);

    auto* matBtns = new QHBoxLayout();
    auto* assignBtn = new QPushButton(QStringLiteral("Assign Material"), body);
    auto* clearBtn = new QPushButton(QStringLiteral("Clear Materials"), body);
    matBtns->addWidget(assignBtn);
    matBtns->addWidget(clearBtn);
    root->addLayout(matBtns);

    root->addStretch(1);
    setWidget(body);

    auto onAnyEdit = [this] { emitCurrent(); };
    connect(sStartSpin_, &QDoubleSpinBox::valueChanged, this, onAnyEdit);
    connect(sEndSpin_, &QDoubleSpinBox::valueChanged, this, onAnyEdit);
    connect(modeCombo_, &QComboBox::currentIndexChanged, this, [this](int idx) {
        laneBox_->setVisible(idx == 1);
        offsetBox_->setVisible(idx == 2);
        emitCurrent();
    });
    connect(sideCombo_, &QComboBox::currentIndexChanged, this, onAnyEdit);
    connect(firstBandSpin_, &QSpinBox::valueChanged, this, onAnyEdit);
    connect(lastBandSpin_, &QSpinBox::valueChanged, this, onAnyEdit);
    connect(tMinSpin_, &QDoubleSpinBox::valueChanged, this, onAnyEdit);
    connect(tMaxSpin_, &QDoubleSpinBox::valueChanged, this, onAnyEdit);

    connect(assignBtn, &QPushButton::clicked, this, [this] {
        const auto reg = buildCurrentRegion();
        if (!reg) return;
        crosssection::SurfacePatch patch{};
        patch.sStart = reg->sStart;
        patch.sEnd = reg->sEnd;
        patch.material = materialFromIndex(materialCombo_->currentIndex());
        if (reg->lateral) {
            patch.hasLateralFilter = true;
            if (const auto* lane = std::get_if<render::LaneRange>(&*reg->lateral)) {
                patch.byLaneIndex = true;
                patch.leftSide = (lane->side == render::CrossSectionSide::Left);
                patch.firstBand = lane->firstBand;
                patch.lastBand = lane->lastBand;
            } else if (const auto* off = std::get_if<render::OffsetRange>(&*reg->lateral)) {
                patch.byLaneIndex = false;
                patch.tMin = off->tMin;
                patch.tMax = off->tMax;
            }
        }
        emit materialAssigned(reg->corridorId, patch);
    });
    connect(clearBtn, &QPushButton::clicked, this, [this] {
        if (corridorId_ != 0) {
            emit materialsCleared(corridorId_);
        }
    });
}
void RegionDock::setRegion(const std::optional<render::SurfaceRegion>& region) {
    if (!region) {
        corridorId_ = 0;
        return;
    }
    corridorId_ = region->corridorId;

    const QSignalBlocker b0(sStartSpin_);
    const QSignalBlocker b1(sEndSpin_);
    const QSignalBlocker b2(modeCombo_);
    const QSignalBlocker b3(sideCombo_);
    const QSignalBlocker b4(firstBandSpin_);
    const QSignalBlocker b5(lastBandSpin_);
    const QSignalBlocker b6(tMinSpin_);
    const QSignalBlocker b7(tMaxSpin_);

    sStartSpin_->setValue(stationM(region->sStart));
    sEndSpin_->setValue(stationM(region->sEnd));

    if (!region->lateral) {
        modeCombo_->setCurrentIndex(0);
    } else if (const auto* lane = std::get_if<render::LaneRange>(&*region->lateral)) {
        modeCombo_->setCurrentIndex(1);
        sideCombo_->setCurrentIndex(lane->side == render::CrossSectionSide::Left ? 0 : 1);
        firstBandSpin_->setValue(static_cast<int>(lane->firstBand));
        lastBandSpin_->setValue(static_cast<int>(lane->lastBand));
    } else if (const auto* off = std::get_if<render::OffsetRange>(&*region->lateral)) {
        modeCombo_->setCurrentIndex(2);
        tMinSpin_->setValue(lengthM(off->tMin));
        tMaxSpin_->setValue(lengthM(off->tMax));
    }
    laneBox_->setVisible(modeCombo_->currentIndex() == 1);
    offsetBox_->setVisible(modeCombo_->currentIndex() == 2);
}

std::optional<render::SurfaceRegion> RegionDock::buildCurrentRegion() const {
    if (corridorId_ == 0) {
        return std::nullopt;
    }
    std::optional<render::LateralSelection> lateral;
    const int mode = modeCombo_->currentIndex();
    if (mode == 1) {
        const auto first = static_cast<std::size_t>(std::max(0, firstBandSpin_->value()));
        const auto last = std::max(
            first, static_cast<std::size_t>(std::max(0, lastBandSpin_->value())));
        lateral = render::LaneRange{
            (sideCombo_->currentIndex() == 0)
                ? render::CrossSectionSide::Left
                : render::CrossSectionSide::Right,
            first,
            last
        };
    } else if (mode == 2) {
        lateral = render::OffsetRange{
            tMinSpin_->value() * metre,
            tMaxSpin_->value() * metre
        };
    }

    return render::SurfaceRegion{
        corridorId_,
        units::origin::station + sStartSpin_->value() * metre,
        units::origin::station + sEndSpin_->value() * metre,
        std::move(lateral)
    };
}

void RegionDock::emitCurrent() {
    if (auto reg = buildCurrentRegion()) {
        emit regionChanged(std::move(reg));
    }
}

} // namespace qt_app
