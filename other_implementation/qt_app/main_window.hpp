#pragma once
#include <QMainWindow>

#include <app/project.hpp>
#include <config/registry.hpp>

class QLabel;

namespace qt_app {

class InspectorDock;
class OutlinerDock;
class RegionDock;
class SettingsDock;
class ViewportWidget;

// Thin top-level desktop shell wiring native actions (tool selection, undo/redo,
// OSM import, AutoFit, edit domain, and Plan2D / Orbit3D camera toggle) onto app::Project.
class MainWindow final : public QMainWindow {
    Q_OBJECT

public:
    MainWindow(
        app::Project& project,
        config::SettingsRegistry& settings,
        QWidget* parent = nullptr);

private:
    void buildToolbar();
    void refreshStatus();

    app::Project& project_;
    config::SettingsRegistry& settings_;
    ViewportWidget* viewport_ = nullptr;
    OutlinerDock* outliner_ = nullptr;
    InspectorDock* inspector_ = nullptr;
    RegionDock* regionDock_ = nullptr;
    SettingsDock* settingsDock_ = nullptr;
    QLabel* statusLabel_ = nullptr;
};

} // namespace qt_app
