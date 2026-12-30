#pragma once
#include <QDockWidget>
#include <app/project.hpp>

class QComboBox;
class QListWidget;
class QSpinBox;

namespace qt_app
{

// Dockable scene outliner (GIS Layer Tree / CAD Xref & Alignment Explorer).
// Reads immutable state from app::Project and invokes intent methods on user action.
class OutlinerDock final : public QDockWidget
{
    Q_OBJECT

public:
    explicit OutlinerDock(app::Project& project, QWidget* parent = nullptr);

    void refresh();

signals:
    void projectModified();
    void corridorSelected(doc::CorridorId corridorId);

private:
    app::Project& project_;
    QListWidget*  layerList_    = nullptr;
    QComboBox*    presetCombo_  = nullptr;
    QSpinBox*     edgeSpin_     = nullptr;
    QListWidget*  corridorList_ = nullptr;
};

} // namespace qt_app
