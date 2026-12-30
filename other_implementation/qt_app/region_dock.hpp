#pragma once
#include <optional>

#include <QDockWidget>

#include <crosssection/profile.hpp>
#include <render/handles.hpp>

class QComboBox;
class QDoubleSpinBox;
class QSpinBox;
class QWidget;

namespace qt_app {

// Controls the active curvilinear SurfaceRegion (sStart..sEnd) x optional
// LateralSelection (LaneRange or metric OffsetRange) and assigns persistent
// surface materials ("Deckschicht" / OpenDRIVE <material>) onto corridors.
class RegionDock final : public QDockWidget {
    Q_OBJECT

public:
    explicit RegionDock(QWidget* parent = nullptr);

    void setRegion(const std::optional<render::SurfaceRegion>& region);

signals:
    void regionChanged(std::optional<render::SurfaceRegion> region);
    void materialAssigned(
        doc::CorridorId corridorId,
        crosssection::SurfacePatch patch);
    void materialsCleared(doc::CorridorId corridorId);

private:
    std::optional<render::SurfaceRegion> buildCurrentRegion() const;
    void emitCurrent();

    doc::CorridorId corridorId_ = 0;
    QDoubleSpinBox* sStartSpin_ = nullptr;
    QDoubleSpinBox* sEndSpin_ = nullptr;
    QComboBox* modeCombo_ = nullptr;
    QWidget* laneBox_ = nullptr;
    QComboBox* sideCombo_ = nullptr;
    QSpinBox* firstBandSpin_ = nullptr;
    QSpinBox* lastBandSpin_ = nullptr;
    QWidget* offsetBox_ = nullptr;
    QDoubleSpinBox* tMinSpin_ = nullptr;
    QDoubleSpinBox* tMaxSpin_ = nullptr;
    QComboBox* materialCombo_ = nullptr;
};

} // namespace qt_app
