#include "main_window.hpp"

#include "inspector_dock.hpp"
#include "outliner_dock.hpp"
#include "region_dock.hpp"
#include "settings_dock.hpp"
#include "viewport_widget.hpp"

#include <QAction>
#include <QActionGroup>
#include <QComboBox>
#include <QFileDialog>
#include <QKeySequence>
#include <QLabel>
#include <QStatusBar>
#include <QString>
#include <QTabWidget>
#include <QToolBar>

namespace qt_app
{

MainWindow::MainWindow(
    app::Project&             project,
    config::SettingsRegistry& settings,
    QWidget*                  parent) : QMainWindow(parent),
                       project_(project),
                       settings_(settings)
{
    setWindowTitle(QStringLiteral("Coordline"));
    resize(1280, 800);

    viewport_ = new ViewportWidget(project_, settings_, this);
    setCentralWidget(viewport_);

    outliner_ = new OutlinerDock(project_, this);
    addDockWidget(Qt::LeftDockWidgetArea, outliner_);

    inspector_ = new InspectorDock(project_, this);
    addDockWidget(Qt::RightDockWidgetArea, inspector_);

    regionDock_ = new RegionDock(this);
    addDockWidget(Qt::RightDockWidgetArea, regionDock_);
    tabifyDockWidget(inspector_, regionDock_);

    settingsDock_ = new SettingsDock(settings_, this);
    addDockWidget(Qt::RightDockWidgetArea, settingsDock_);
    tabifyDockWidget(regionDock_, settingsDock_);
    setTabPosition(Qt::RightDockWidgetArea, QTabWidget::North);
    inspector_->raise();

    statusLabel_ = new QLabel(this);
    statusBar()->addPermanentWidget(statusLabel_);

    buildToolbar();
    connect(viewport_, &ViewportWidget::sceneChanged, this, &MainWindow::refreshStatus);
    connect(outliner_, &OutlinerDock::projectModified, this, [this] {
        viewport_->update();
        refreshStatus();
    });
    connect(outliner_, &OutlinerDock::corridorSelected, this, [this](doc::CorridorId id) {
        inspector_->setActiveCorridor(id);
    });
    connect(inspector_, &InspectorDock::projectModified, this, [this] {
        viewport_->update();
        refreshStatus();
    });
    connect(regionDock_, &RegionDock::regionChanged, this, [this](auto region) {
        viewport_->setActiveRegion(std::move(region));
    });
    connect(settingsDock_, &SettingsDock::settingsChanged, this, [this] {
        viewport_->invalidateScene();
    });
    refreshStatus();
}

void MainWindow::buildToolbar()
{
    QToolBar* bar = addToolBar(QStringLiteral("Tools"));
    bar->setObjectName(QStringLiteral("MainTools"));

    auto*    toolGroup = new QActionGroup(this);
    QAction* actSelect = bar->addAction(QStringLiteral("Select (1)"));
    QAction* actInsert = bar->addAction(QStringLiteral("Insert (2)"));
    QAction* actDelete = bar->addAction(QStringLiteral("Delete (3)"));
    for (QAction* act : {actSelect, actInsert, actDelete})
    {
        act->setCheckable(true);
        toolGroup->addAction(act);
    }
    actInsert->setChecked(true);
    project_.session().dispatch(editor::Action::ToolInsert);

    connect(actSelect, &QAction::triggered, this, [this] {
        project_.session().dispatch(editor::Action::ToolSelect);
        refreshStatus();
    });
    connect(actInsert, &QAction::triggered, this, [this] {
        project_.session().dispatch(editor::Action::ToolInsert);
        refreshStatus();
    });
    connect(actDelete, &QAction::triggered, this, [this] {
        project_.session().dispatch(editor::Action::ToolDelete);
        refreshStatus();
    });
    bar->addSeparator();
    QAction* actUndo = bar->addAction(QStringLiteral("Undo"));
    actUndo->setShortcut(QKeySequence::Undo);
    connect(actUndo, &QAction::triggered, this, [this] {
        project_.session().undo();
        viewport_->update();
        refreshStatus();
    });

    QAction* actRedo = bar->addAction(QStringLiteral("Redo"));
    actRedo->setShortcut(QKeySequence::Redo);
    connect(actRedo, &QAction::triggered, this, [this] {
        project_.session().redo();
        viewport_->update();
        refreshStatus();
    });

    bar->addSeparator();
    QAction* actImport = bar->addAction(QStringLiteral("Import OSM..."));
    connect(actImport, &QAction::triggered, this, [this] {
        const QString chosen = QFileDialog::getOpenFileName(
            this,
            QStringLiteral("Import OSM Extract"),
            QString(),
            QStringLiteral("OSM Files (*.osm.pbf *.osm *.osm.gz *.osm.bz2);;All Files (*)"));
        if (chosen.isEmpty()) return;
        project_.importOsmLayer(chosen.toStdString(), fit2d::SourcePreset::Osm);
        viewport_->update();
        refreshStatus();
    });

    QAction* actAutoFit = bar->addAction(QStringLiteral("AutoFit"));
    actAutoFit->setCheckable(true);
    connect(actAutoFit, &QAction::toggled, this, [this](bool enabled) {
        project_.document().setCompileMode(
            enabled ? chain2d::CompileMode::AutoFit : chain2d::CompileMode::Strict);
        project_.snapshots().publish(project_.document().buildSnapshot());
        viewport_->update();
        refreshStatus();
    });

    bar->addSeparator();
    auto* domainCombo = new QComboBox(bar);
    domainCombo->addItems({QStringLiteral("Horizontal"),
                           QStringLiteral("Longitudinal"),
                           QStringLiteral("Cross-Section"),
                           QStringLiteral("Span (s, t)")});
    connect(domainCombo, &QComboBox::currentIndexChanged, this, [this](int idx) {
        const auto domain =
            (idx == 1) ? render::EditDomain::Longitudinal :
            (idx == 2) ? render::EditDomain::CrossSection :
            (idx == 3) ? render::EditDomain::Span :
                         render::EditDomain::Horizontal;
        viewport_->setEditDomain(domain);
    });
    bar->addWidget(domainCombo);

    QAction* actOrbit = bar->addAction(QStringLiteral("Orbit 3D"));
    actOrbit->setCheckable(true);
    connect(actOrbit, &QAction::toggled, this, [this](bool enabled) {
        viewport_->setViewMode(enabled ? render::ViewMode::Orbit3D : render::ViewMode::Plan2D);
    });

    bar->addSeparator();
    bar->addAction(regionDock_->toggleViewAction());
    bar->addAction(settingsDock_->toggleViewAction());

    connect(regionDock_, &RegionDock::materialAssigned, this,
            [this](doc::CorridorId cid, crosssection::SurfacePatch patch) {
                if (project_.assignCorridorMaterial(cid, patch))
                {
                    viewport_->update();
                    refreshStatus();
                }
            });
    connect(regionDock_, &RegionDock::materialsCleared, this, [this](doc::CorridorId cid) {
        if (project_.clearCorridorMaterials(cid))
        {
            viewport_->update();
            refreshStatus();
        }
    });
}

void MainWindow::refreshStatus()
{
    outliner_->refresh();
    inspector_->refresh();
    regionDock_->setRegion(viewport_->activeRegion());
    const auto        snap          = project_.snapshots().load();
    const std::size_t corridorCount = snap ? snap->corridors.size() : 0;
    const std::size_t layerCount    = project_.referenceLayers().size();
    statusLabel_->setText(
        QStringLiteral("Corridors: %1 | Ref layers: %2")
            .arg(corridorCount)
            .arg(layerCount));
}

} // namespace qt_app
