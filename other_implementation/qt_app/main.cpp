#include "main_window.hpp"

#include <QApplication>
#include <QSurfaceFormat>
#include <app/project.hpp>
#include <config/registry.hpp>

int main(int argc, char* argv[])
{
    int status = 0;
    {
        QSurfaceFormat fmt;
        fmt.setVersion(3, 3);
        fmt.setProfile(QSurfaceFormat::CoreProfile);
        QSurfaceFormat::setDefaultFormat(fmt);

        QApplication app(argc, argv);

        config::SettingsRegistry settings;
        settings.loadIni("project.ini");
        settings.loadIni("user.ini");

        app::Project       project;
        qt_app::MainWindow window(project, settings);
        window.show();
        status = app.exec();
    }
    return status;
}
