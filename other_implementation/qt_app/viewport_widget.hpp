#pragma once
#include "render/handles.hpp"

#include <QOpenGLFunctions_3_3_Core>
#include <QOpenGLWidget>
#include <app/project.hpp>
#include <config/registry.hpp>
#include <cstdint>
#include <doc/snapshot.hpp>
#include <optional>
#include <render/camera_rig.hpp>
#include <render/scene_cache.hpp>
#include <unordered_map>

class QKeyEvent;
class QMouseEvent;
class QWheelEvent;

namespace qt_app
{

// Thin OpenGL viewport adapter over toolkit-free render::CameraRig and render::SceneCache.
// Equivalent role: CAD / road-design canvas (oddlot RoadEditor view, RoadRunner 2D/3D viewport).
class ViewportWidget final : public QOpenGLWidget, protected QOpenGLFunctions_3_3_Core
{
    Q_OBJECT

public:
    ViewportWidget(
        app::Project&                   project,
        const config::SettingsRegistry& settings,
        QWidget*                        parent = nullptr);
    ~ViewportWidget() override;

    render::CameraRig& cameraRig() noexcept { return cameraRig_; }

    void setViewMode(render::ViewMode mode);
    void setEditDomain(render::EditDomain domain);

    render::EditDomain editDomain() const noexcept { return editDomain_; }
    
    const std::optional<render::SurfaceRegion>& activeRegion() const noexcept {
        return activeRegion_;
    }
    void setActiveRegion(std::optional<render::SurfaceRegion> region);

    void invalidateScene();

signals:
    void sceneChanged();

protected:
    void initializeGL() override;
    void resizeGL(int w, int h) override;
    void paintGL() override;

    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;

private:
    struct GpuCorridorBuffer
    {
        std::uint64_t uploadedVersion = 0;
        GLuint        vao             = 0;
        GLuint        vbo             = 0;
        GLsizei       vertexCount     = 0;
        GLuint        triVao          = 0;
        GLuint        triVbo          = 0;
        GLsizei       triVertexCount  = 0;
    };

    void syncGpuBuffers();
    void destroyGpuBuffer(GpuCorridorBuffer& buf) noexcept;

    app::Project&                                          project_;
    const config::SettingsRegistry&                        settings_;
    render::CameraRig                                      cameraRig_;
    render::SceneCache                                     sceneCache_;
    render::EditDomain                                     editDomain_ = render::EditDomain::Horizontal;
    std::optional<render::SurfaceRegion>                   activeRegion_;
    std::optional<render::HandleDescriptor>                draggedHandle_;
    std::optional<vprofile::ProfileSpec>                   dragBeforeVp_;
    std::optional<crosssection::CrossSectionSpec>          dragBeforeXsec_;
    std::optional<render::HoverFeedback>                   hover_;
    GLuint                                                 program_      = 0;
    double                                                 lastX_        = 0.0;
    double                                                 lastY_        = 0.0;
    bool                                                   leftDragging_ = false;
    std::unordered_map<doc::CorridorId, GpuCorridorBuffer> gpuBuffers_;
    std::unordered_map<app::LayerId, GpuCorridorBuffer>    refBuffers_;
};

} // namespace qt_app
