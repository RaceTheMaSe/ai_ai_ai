#include "outliner_dock.hpp"

#include <cstddef>

#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QListWidgetItem>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QString>
#include <QVBoxLayout>
#include <QWidget>

namespace qt_app {
namespace {

constexpr int kIdRole = Qt::UserRole;

fit2d::SourcePreset presetFromIndex(int idx) noexcept {
    if (idx == 1) return fit2d::SourcePreset::MobileMapping;
    if (idx == 2) return fit2d::SourcePreset::Cad;
    return fit2d::SourcePreset::Osm;
}

int indexFromPreset(fit2d::SourcePreset preset) noexcept {
    if (preset == fit2d::SourcePreset::MobileMapping) return 1;
    if (preset == fit2d::SourcePreset::Cad) return 2;
    return 0;
}

} // namespace
OutlinerDock::OutlinerDock(app::Project& project, QWidget* parent)
    : QDockWidget(QStringLiteral("Outliner"), parent), project_(project)
{
    setObjectName(QStringLiteral("OutlinerDock"));

    auto* body = new QWidget(this);
    auto* layout = new QVBoxLayout(body);

    layout->addWidget(new QLabel(QStringLiteral("Reference Layers (Xref / GIS)"), body));
    layerList_ = new QListWidget(body);
    layout->addWidget(layerList_);

    auto* fitRow = new QHBoxLayout();
    presetCombo_ = new QComboBox(body);
    presetCombo_->addItems({
        QStringLiteral("OSM"),
        QStringLiteral("MobileMapping"),
        QStringLiteral("CAD")
    });
    auto* refitBtn = new QPushButton(QStringLiteral("Refit"), body);
    fitRow->addWidget(presetCombo_);
    fitRow->addWidget(refitBtn);
    layout->addLayout(fitRow);

    auto* promoteRow = new QHBoxLayout();
    edgeSpin_ = new QSpinBox(body);
    edgeSpin_->setMinimum(0);
    edgeSpin_->setPrefix(QStringLiteral("Edge #"));
    auto* promoteBtn = new QPushButton(QStringLiteral("Promote -> Corridor"), body);
    promoteRow->addWidget(edgeSpin_);
    promoteRow->addWidget(promoteBtn);
    layout->addLayout(promoteRow);

    layout->addWidget(new QLabel(QStringLiteral("Corridors (Alignments / Achsen)"), body));
    corridorList_ = new QListWidget(body);
    layout->addWidget(corridorList_);

    setWidget(body);
    connect(layerList_, &QListWidget::itemChanged, this, [this](QListWidgetItem* item) {
        if (!item) return;
        const auto id = static_cast<app::LayerId>(item->data(kIdRole).toULongLong());
        const bool visible = (item->checkState() == Qt::Checked);
        if (project_.setLayerVisible(id, visible)) {
            emit projectModified();
        }
    });

    connect(layerList_, &QListWidget::currentItemChanged, this, [this](QListWidgetItem* cur) {
        if (!cur) return;
        const auto id = static_cast<app::LayerId>(cur->data(kIdRole).toULongLong());
        const app::ReferenceLayer* layer = project_.findLayer(id);
        if (!layer) return;
        const QSignalBlocker block(presetCombo_);
        presetCombo_->setCurrentIndex(indexFromPreset(layer->preset));
        edgeSpin_->setMaximum(layer->edges.empty() ? 0 : static_cast<int>(layer->edges.size() - 1));
    });

    connect(refitBtn, &QPushButton::clicked, this, [this] {
        QListWidgetItem* cur = layerList_->currentItem();
        if (!cur) return;
        const auto id = static_cast<app::LayerId>(cur->data(kIdRole).toULongLong());
        if (project_.refitLayer(id, presetFromIndex(presetCombo_->currentIndex()))) {
            emit projectModified();
        }
    });

    connect(promoteBtn, &QPushButton::clicked, this, [this] {
        QListWidgetItem* cur = layerList_->currentItem();
        if (!cur) return;
        const auto id = static_cast<app::LayerId>(cur->data(kIdRole).toULongLong());
        const auto edgeIdx = static_cast<std::size_t>(edgeSpin_->value());
        if (project_.promoteEdgeToCorridor(id, edgeIdx).has_value()) {
            refresh();
            emit projectModified();
        }
    });

    connect(corridorList_, &QListWidget::currentItemChanged, this, [this](QListWidgetItem* cur) {
        if (!cur) return;
        const auto id = static_cast<doc::CorridorId>(cur->data(kIdRole).toULongLong());
        if (id != 0) {
            emit corridorSelected(id);
        }
    });

    refresh();
}
void OutlinerDock::refresh() {
    const QSignalBlocker blockLayers(layerList_);
    const int prevLayerRow = layerList_->currentRow();
    layerList_->clear();

    for (const app::ReferenceLayer& layer : project_.referenceLayers()) {
        const QString label = QStringLiteral("%1 (%2 edges)")
            .arg(QString::fromStdString(layer.name))
            .arg(layer.edges.size());
        auto* item = new QListWidgetItem(label, layerList_);
        item->setData(kIdRole, static_cast<qulonglong>(layer.id));
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(layer.visible ? Qt::Checked : Qt::Unchecked);
    }
    if (prevLayerRow >= 0 && prevLayerRow < layerList_->count()) {
        layerList_->setCurrentRow(prevLayerRow);
    } else if (layerList_->count() > 0) {
        layerList_->setCurrentRow(0);
    }

    corridorList_->clear();
    const auto snap = project_.snapshots().load();
    if (!snap) return;

    for (const auto& state : snap->corridors) {
        if (!state) continue;
        const QString kind =
            (state->elementChain != nullptr) ? QStringLiteral("Elements") : QStringLiteral("PI");
        QString label = QStringLiteral("Corridor #%1 [%2]")
            .arg(state->id)
            .arg(kind);
        if (state->externalRef.has_value()) {
            label += QStringLiteral(" (%1:%2)")
                .arg(QString::fromStdString(state->externalRef->source))
                .arg(QString::fromStdString(state->externalRef->externalId));
        }
        auto* item = new QListWidgetItem(label, corridorList_);
        item->setData(kIdRole, static_cast<qulonglong>(state->id));
    }
}

} // namespace qt_app
