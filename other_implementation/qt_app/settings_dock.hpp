#pragma once
#include <QDockWidget>

#include <config/registry.hpp>

class QVBoxLayout;

namespace qt_app {

// Auto-generated settings dock built by iterating config::SettingsRegistry::entries().
// Equivalent role: CAD / GIS Options dialog (QGIS Options, AutoCAD OPTIONS).
class SettingsDock final : public QDockWidget {
    Q_OBJECT

public:
    explicit SettingsDock(
        config::SettingsRegistry& settings,
        QWidget* parent = nullptr);

signals:
    void settingsChanged();

private:
    void rebuildForm();

    config::SettingsRegistry& settings_;
    QVBoxLayout* contentLayout_ = nullptr;
};

} // namespace qt_app
