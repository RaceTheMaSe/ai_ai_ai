#pragma once
#include <QDockWidget>

#include <app/project.hpp>

class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QListWidget;
class QSpinBox;
class QWidget;

namespace qt_app {

// Context-sensitive alignment inspector (Civil 3D Alignment Properties /
// oddlot Track Editor). Edits cross-section templates, free-station banking
// keys, vertical profile PVIs ("Höhenplan"), PiChain corners, and ElementChain
// segments via app::Project and doc::History.
class InspectorDock final : public QDockWidget {
    Q_OBJECT

public:
    explicit InspectorDock(app::Project& project, QWidget* parent = nullptr);

    void setActiveCorridor(doc::CorridorId corridorId);
    void refresh();

signals:
    void projectModified();
private:
    app::Project& project_;
    doc::CorridorId activeCorridor_ = 0;

    QLabel* headerLabel_ = nullptr;
    QComboBox* xsecCombo_ = nullptr;

    QWidget* slopePanel_ = nullptr;
    QListWidget* slopeList_ = nullptr;
    QDoubleSpinBox* slopeStationSpin_ = nullptr;
    QDoubleSpinBox* slopeLeftSpin_ = nullptr;
    QDoubleSpinBox* slopeRightSpin_ = nullptr;

    QWidget* vprofilePanel_ = nullptr;
    QListWidget* vprofileList_ = nullptr;
    QDoubleSpinBox* pviStationSpin_ = nullptr;
    QDoubleSpinBox* pviElevSpin_ = nullptr;
    QDoubleSpinBox* pviRadiusSpin_ = nullptr;

    QWidget* piPanel_ = nullptr;
    QDoubleSpinBox* piRadiusSpin_ = nullptr;
    QDoubleSpinBox* piClothoidSpin_ = nullptr;

    QWidget* elemPanel_ = nullptr;
    QListWidget* elemList_ = nullptr;
    QComboBox* appendKindCombo_ = nullptr;
    QDoubleSpinBox* appendLenSpin_ = nullptr;
    QDoubleSpinBox* appendStartKSpin_ = nullptr;
    QDoubleSpinBox* appendEndKSpin_ = nullptr;
    QDoubleSpinBox* splitOffsetSpin_ = nullptr;
    QSpinBox* mergeTargetSpin_ = nullptr;
};

} // namespace qt_app
