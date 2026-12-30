#include "viewport_widget.hpp"

#include <QByteArray>
#include <QFile>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <curve2d/project.hpp>
#include <doc/source_commands.hpp>
#include <units/quantity.hpp>
#include <unordered_map>
#include <utility>
#include <vector>

namespace qt_app
{
namespace
{

using mp_units::one;
using mp_units::si::metre;

// Reserved keys in refBuffers_ below real LayerIds (which start at 10).
constexpr app::LayerId kGridBufferKey   = 0;
constexpr app::LayerId kHoverBufferKey  = 1;
constexpr app::LayerId kHandleBufferKey = 2;

GLuint compileResourceShader(
    QOpenGLFunctions_3_3_Core& gl,
    GLenum                     type,
    const char*                resourcePath)
{
    QFile file(QString::fromLatin1(resourcePath));
    if (!file.open(QIODevice::ReadOnly))
    {
        return 0;
    }
    const QByteArray bytes  = file.readAll();
    const char*      src    = bytes.constData();
    const GLint      len    = static_cast<GLint>(bytes.size());
    const GLuint     shader = gl.glCreateShader(type);
    gl.glShaderSource(shader, 1, &src, &len);
    gl.glCompileShader(shader);
    return shader;
}

std::uint8_t qtButtonMask(Qt::MouseButtons buttons) noexcept
{
    std::uint8_t mask = 0;
    if (buttons.testFlag(Qt::LeftButton))
    {
        mask |= static_cast<std::uint8_t>(render::PointerButton::Left);
    }
    if (buttons.testFlag(Qt::MiddleButton))
    {
        mask |= static_cast<std::uint8_t>(render::PointerButton::Middle);
    }
    if (buttons.testFlag(Qt::RightButton))
    {
        mask |= static_cast<std::uint8_t>(render::PointerButton::Right);
    }
    return mask;
}

viewport::NormalizedScreenPoint pixelToNdc(double x, double y, double w, double h) noexcept
{
    return viewport::NormalizedScreenPoint{
        (2.0 * x / std::max(1.0, w)) - 1.0,
        1.0 - (2.0 * y / std::max(1.0, h))};
}

std::optional<units::Station> projectStationOnCorridor(
    const doc::CorridorState& state,
    geom::Point2              xy,
    units::Length             maxDist = 5000.0 * metre)
{
    if (!state.compiled || state.compiled->elements.empty())
    {
        return std::nullopt;
    }
    const auto hit = curve2d::pickNearest(
        state.compiled->elements,
        state.compiled->bounds,
        xy,
        maxDist);
    return hit ? std::optional<units::Station>{hit->sample.station} : std::nullopt;
}

struct CenterlineHit
{
    doc::CorridorId corridorId = 0;
    units::Station  station{};
};

std::optional<CenterlineHit> pickClosestCenterlineScreen(
    const doc::Snapshot&    snap,
    const viewport::Camera& cam,
    double                  vpWidthPx,
    double                  vpHeightPx,
    double                  cursorXPx,
    double                  cursorYPx,
    units::Elevation        fallbackZ,
    double                  tolerancePx)
{
    std::optional<CenterlineHit> best;
    double                       bestDistPx = tolerancePx;

    for (const auto& state : snap.corridors)
    {
        if (!state || !state->compiled || state->compiled->elements.empty())
        {
            continue;
        }
        for (const curve2d::Element& el : state->compiled->elements)
        {
            constexpr int kPickSamples = 32;
            for (int i = 0; i <= kPickSamples; ++i)
            {
                const double           t   = static_cast<double>(i) / kPickSamples;
                const curve2d::Sample  smp = el.evaluate(t * el.length);
                const units::Elevation z   = state->verticalProfile ? vprofile::sampleElevation(
                                                                        *state->verticalProfile, smp.station, fallbackZ)
                                                                        .elevation :
                                                                      fallbackZ;
                const auto             ndc = cam.project(geom::Point3{
                    smp.frame.origin.east,
                    smp.frame.origin.north,
                    z});
                if (!ndc) continue;
                const double sx     = (ndc->x + 1.0) * 0.5 * vpWidthPx;
                const double sy     = (1.0 - ndc->y) * 0.5 * vpHeightPx;
                const double distPx = std::hypot(sx - cursorXPx, sy - cursorYPx);
                if (distPx <= bestDistPx)
                {
                    bestDistPx = distPx;
                    best       = CenterlineHit{state->id, smp.station};
                }
            }
        }
    }
    return best;
}

struct ScreenVertex
{
    float ndcX = 0.0f;
    float ndcY = 0.0f;
    float r    = 1.0f;
    float g    = 1.0f;
    float b    = 1.0f;
    float a    = 1.0f;
};

void uploadScreenVertices(
    QOpenGLFunctions_3_3_Core&       gl,
    GLuint&                          vao,
    GLuint&                          vbo,
    const std::vector<ScreenVertex>& packed,
    GLsizei&                         outCount)
{
    if (vao == 0)
    {
        gl.glGenVertexArrays(1, &vao);
        gl.glGenBuffers(1, &vbo);
    }
    gl.glBindVertexArray(vao);
    gl.glBindBuffer(GL_ARRAY_BUFFER, vbo);
    gl.glBufferData(
        GL_ARRAY_BUFFER,
        static_cast<GLsizeiptr>(packed.size() * sizeof(ScreenVertex)),
        packed.data(),
        GL_DYNAMIC_DRAW);
    gl.glEnableVertexAttribArray(0);
    gl.glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(ScreenVertex), nullptr);
    gl.glEnableVertexAttribArray(1);
    gl.glVertexAttribPointer(
        1, 4, GL_FLOAT, GL_FALSE, sizeof(ScreenVertex),
        reinterpret_cast<const void*>(offsetof(ScreenVertex, r)));
    outCount = static_cast<GLsizei>(packed.size());
}

} // namespace

ViewportWidget::ViewportWidget(
    app::Project&                   project,
    const config::SettingsRegistry& settings,
    QWidget*                        parent) : QOpenGLWidget(parent),
                       project_(project),
                       settings_(settings)
{
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    sceneCache_.setAnchor(geom::Point3{
        units::origin::east + 0.0 * metre,
        units::origin::north + 0.0 * metre,
        units::origin::elevation + 0.0 * metre});
}

ViewportWidget::~ViewportWidget()
{
    if (!context()) return;
    makeCurrent();
    for (auto& [_, buf] : refBuffers_)
    {
        destroyGpuBuffer(buf);
    }
    refBuffers_.clear();
    for (auto& [_, buf] : gpuBuffers_)
    {
        destroyGpuBuffer(buf);
    }
    gpuBuffers_.clear();
    if (program_ != 0)
    {
        glDeleteProgram(program_);
        program_ = 0;
    }
    doneCurrent();
}

void ViewportWidget::setViewMode(render::ViewMode mode)
{
    cameraRig_.setViewMode(mode);
    update();
}

void ViewportWidget::setEditDomain(render::EditDomain domain)
{
    editDomain_ = domain;
    draggedHandle_.reset();
    dragBeforeVp_.reset();
    dragBeforeXsec_.reset();
    leftDragging_ = false;
    update();
}

void ViewportWidget::invalidateScene()
{
    sceneCache_.setAnchor(sceneCache_.anchor());
    update();
}

void ViewportWidget::destroyGpuBuffer(GpuCorridorBuffer& buf) noexcept
{
    if (buf.vbo != 0)
    {
        glDeleteBuffers(1, &buf.vbo);
        buf.vbo = 0;
    }
    if (buf.vao != 0)
    {
        glDeleteVertexArrays(1, &buf.vao);
        buf.vao = 0;
    }
    buf.vertexCount = 0;
    if (buf.triVbo != 0)
    {
        glDeleteBuffers(1, &buf.triVbo);
        buf.triVbo = 0;
    }
    if (buf.triVao != 0)
    {
        glDeleteVertexArrays(1, &buf.triVao);
        buf.triVao = 0;
    }
    buf.triVertexCount = 0;
}

void ViewportWidget::initializeGL()
{
    initializeOpenGLFunctions();
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    const GLuint vs = compileResourceShader(*this, GL_VERTEX_SHADER, ":/shaders/line.vert");
    const GLuint fs = compileResourceShader(*this, GL_FRAGMENT_SHADER, ":/shaders/line.frag");
    if (vs != 0 && fs != 0)
    {
        program_ = glCreateProgram();
        glAttachShader(program_, vs);
        glAttachShader(program_, fs);
        glLinkProgram(program_);
    }
    if (vs != 0) glDeleteShader(vs);
    if (fs != 0) glDeleteShader(fs);
}

void ViewportWidget::resizeGL(int w, int h)
{
    cameraRig_.setViewportSize(render::ViewportSize{
        static_cast<double>(w),
        static_cast<double>(h)});
}

void ViewportWidget::syncGpuBuffers()
{
    const viewport::Camera& cam = cameraRig_.camera();
    const double            mPerPx =
        (cam.worldTolerance(1.0, static_cast<double>(height()), cam.target) / (1.0 * metre))
            .numerical_value_in(one);

    const auto snap = project_.snapshots().load();
    if (snap)
    {
        sceneCache_.sync(*snap, settings_, mPerPx);
    }
    sceneCache_.syncReferenceLayers(project_.referenceLayers(), settings_);

    const geom::Point3        anchor = sceneCache_.anchor();
    std::vector<ScreenVertex> packed;

    auto projectVertex = [&](const render::RenderVertex& v) {
        return cam.project(anchor + geom::Vector3<units::Length>{static_cast<double>(v.x) * metre, static_cast<double>(v.y) * metre, static_cast<double>(v.z) * metre});
    };

    auto pushScreenV = [&](const viewport::NormalizedScreenPoint& ndc, std::uint32_t rgba) {
        packed.push_back(ScreenVertex{
            static_cast<float>(ndc.x),
            static_cast<float>(ndc.y),
            static_cast<float>((rgba >> 24) & 0xffu) / 255.0f,
            static_cast<float>((rgba >> 16) & 0xffu) / 255.0f,
            static_cast<float>((rgba >> 8) & 0xffu) / 255.0f,
            static_cast<float>(rgba & 0xffu) / 255.0f});
    };
    auto syncMap = [&](const auto& sourceMap, auto& targetMap) {
        for (auto it = targetMap.begin(); it != targetMap.end();)
        {
            if (!sourceMap.contains(it->first))
            {
                destroyGpuBuffer(it->second);
                it = targetMap.erase(it);
            }
            else
            {
                ++it;
            }
        }
        for (const auto& [id, mesh] : sourceMap)
        {
            GpuCorridorBuffer& buf = targetMap[id];

            packed.clear();
            packed.reserve(mesh.lineSegments.size());
            for (std::size_t idx = 0; idx + 1 < mesh.lineSegments.size(); idx += 2)
            {
                const auto& v0 = mesh.lineSegments[idx];
                const auto& v1 = mesh.lineSegments[idx + 1];
                const auto  n0 = projectVertex(v0);
                const auto  n1 = projectVertex(v1);
                if (!n0 || !n1) continue;
                pushScreenV(*n0, v0.rgba);
                pushScreenV(*n1, v1.rgba);
            }
            uploadScreenVertices(*this, buf.vao, buf.vbo, packed, buf.vertexCount);

            packed.clear();
            packed.reserve(mesh.ribbonTriangles.size());
            for (std::size_t idx = 0; idx + 2 < mesh.ribbonTriangles.size(); idx += 3)
            {
                const auto& t0 = mesh.ribbonTriangles[idx];
                const auto& t1 = mesh.ribbonTriangles[idx + 1];
                const auto& t2 = mesh.ribbonTriangles[idx + 2];
                const auto  p0 = projectVertex(t0);
                const auto  p1 = projectVertex(t1);
                const auto  p2 = projectVertex(t2);
                if (!p0 || !p1 || !p2) continue;
                pushScreenV(*p0, t0.rgba);
                pushScreenV(*p1, t1.rgba);
                pushScreenV(*p2, t2.rgba);
            }
            uploadScreenVertices(*this, buf.triVao, buf.triVbo, packed, buf.triVertexCount);
            buf.uploadedVersion = mesh.uploadVersion;
        }
    };

    std::unordered_map<app::LayerId, render::CorridorMesh> bgLayers;
    for (const auto& [id, mesh] : sceneCache_.referenceLayers())
    {
        bgLayers.emplace(id + 10, mesh);
    }
    render::CorridorMesh gridMesh{};
    gridMesh.lineSegments = render::buildGridLines(
        cameraRig_, static_cast<double>(height()), anchor, settings_);
    bgLayers.emplace(kGridBufferKey, std::move(gridMesh));

    render::CorridorMesh hoverMesh{};
    hoverMesh.lineSegments = render::buildHoverLines(hover_, anchor, mPerPx, settings_);
    bgLayers.emplace(kHoverBufferKey, std::move(hoverMesh));

    render::CorridorMesh handleMesh{};
    if (snap && editDomain_ != render::EditDomain::Horizontal)
    {
        const auto handles      = render::buildHandles(*snap, editDomain_, anchor, activeRegion_);
        handleMesh.lineSegments = render::buildHandleLines(handles, anchor, mPerPx, settings_);
        if (editDomain_ == render::EditDomain::Span)
        {
            handleMesh.ribbonTriangles =
                render::buildRegionHighlight(*snap, activeRegion_, anchor, settings_);
        }
    }
    bgLayers.emplace(kHandleBufferKey, std::move(handleMesh));

    syncMap(bgLayers, refBuffers_);
    syncMap(sceneCache_.corridors(), gpuBuffers_);
}

void ViewportWidget::paintGL()
{
    glClearColor(0.10f, 0.11f, 0.13f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    if (program_ == 0) return;

    syncGpuBuffers();
    glUseProgram(program_);

    glLineWidth(1.0f);
    if (const auto it = refBuffers_.find(kGridBufferKey);
        it != refBuffers_.end() && it->second.vertexCount > 0)
    {
        glBindVertexArray(it->second.vao);
        glDrawArrays(GL_LINES, 0, it->second.vertexCount);
    }

    glLineWidth(1.5f);
    for (const auto& [id, buf] : refBuffers_)
    {
        if (id < 10 || buf.vertexCount <= 0) continue;
        glBindVertexArray(buf.vao);
        glDrawArrays(GL_LINES, 0, buf.vertexCount);
    }

    for (const auto& [_, buf] : gpuBuffers_)
    {
        if (buf.triVertexCount <= 0) continue;
        glBindVertexArray(buf.triVao);
        glDrawArrays(GL_TRIANGLES, 0, buf.triVertexCount);
    }

    // Active (s, t) SurfaceRegion highlight ribbon sits right on top of the road ribbon
    // and underneath the centerline/comb lines so centerlines stay sharp.
    if (const auto it = refBuffers_.find(kHandleBufferKey);
        it != refBuffers_.end() && it->second.triVertexCount > 0)
    {
        glBindVertexArray(it->second.triVao);
        glDrawArrays(GL_TRIANGLES, 0, it->second.triVertexCount);
    }

    glLineWidth(2.5f);
    for (const auto& [_, buf] : gpuBuffers_)
    {
        if (buf.vertexCount <= 0) continue;
        glBindVertexArray(buf.vao);
        glDrawArrays(GL_LINES, 0, buf.vertexCount);
    }

    glLineWidth(2.0f);
    for (const app::LayerId overlayKey : {kHoverBufferKey, kHandleBufferKey})
    {
        if (const auto it = refBuffers_.find(overlayKey);
            it != refBuffers_.end() && it->second.vertexCount > 0)
        {
            glBindVertexArray(it->second.vao);
            glDrawArrays(GL_LINES, 0, it->second.vertexCount);
        }
    }
}

void ViewportWidget::mousePressEvent(QMouseEvent* event)
{
    lastX_ = event->position().x();
    lastY_ = event->position().y();
    if (event->button() != Qt::LeftButton)
    {
        return;
    }

    const units::Elevation workZ = sceneCache_.anchor().elevation;
    const auto&            cam   = cameraRig_.camera();
    const units::Length    cTol  = cam.worldTolerance(
        settings_.viewport.curvePickPx(), static_cast<double>(height()), cam.target);

    if (editDomain_ != render::EditDomain::Horizontal)
    {
        const auto snap = project_.snapshots().load();
        if (!snap) return;
        const auto handles = render::buildHandles(
            *snap, editDomain_, sceneCache_.anchor(), activeRegion_);
        const render::ViewportSize vpSize{
            static_cast<double>(width()), static_cast<double>(height())};
        if (const auto picked = render::pickHandle(
                handles, cam, vpSize, lastX_, lastY_, 12.0))
        {
            draggedHandle_  = *picked;
            dragBeforeVp_   = project_.document().verticalProfileFor(picked->corridorId);
            dragBeforeXsec_ = project_.document().crossSectionFor(picked->corridorId);
            return;
        }

        // Empty centerline click: insert a new PVI (Longitudinal) or CrossSlopeKey
        // (CrossSection) initialized from the curve's current sampled value at s.
        const auto xy      = cameraRig_.pickWorkPlane(lastX_, lastY_, workZ);
        const auto lineHit = pickClosestCenterlineScreen(
            *snap,
            cam,
            static_cast<double>(width()),
            static_cast<double>(height()),
            lastX_,
            lastY_,
            workZ,
            14.0);
        if (!lineHit) return;

        const auto state = snap->find(lineHit->corridorId);
        if (!state) return;

        if (editDomain_ == render::EditDomain::Longitudinal)
        {
            const units::Elevation         sampledZ = state->verticalProfile ? vprofile::sampleElevation(
                                                                           *state->verticalProfile, lineHit->station, workZ)
                                                                           .elevation :
                                                                               workZ;
            const vprofile::VerticalVertex pvi{
                lineHit->station,
                sampledZ,
                2000.0 * metre};
            if (project_.upsertCorridorVerticalVertex(lineHit->corridorId, pvi))
            {
                emit sceneChanged();
                update();
            }
        }
        else if (editDomain_ == render::EditDomain::CrossSection && state->crossSection)
        {
            const auto q = crosssection::sampleCrossSlope(
                *state->crossSection, lineHit->station);
            const crosssection::CrossSlopeKey key{
                lineHit->station,
                q.left,
                q.right};
            if (project_.upsertCorridorSlopeKey(lineHit->corridorId, key))
            {
                emit sceneChanged();
                update();
            }
        }
        else if (editDomain_ == render::EditDomain::Span)
        {
            activeRegion_ = render::SurfaceRegion{
                lineHit->corridorId,
                lineHit->station,
                lineHit->station + 40.0 * metre,
                std::nullopt};
            emit sceneChanged();
            update();
        }

        return;
    }

    if (const auto hit = cameraRig_.pickWorkPlane(lastX_, lastY_, workZ))
    {
        const units::Length vTol = cam.worldTolerance(
            settings_.viewport.vertexPickPx(), static_cast<double>(height()), cam.target);
        project_.session().onPrimaryPress(
            *hit,
            vTol,
            cTol,
            settings_.viewport.defaultRadius(),
            settings_.viewport.defaultClothoid());
        leftDragging_ = (project_.session().activeTool() == editor::Tool::Select);
        emit sceneChanged();
        update();
    }
}

void ViewportWidget::mouseMoveEvent(QMouseEvent* event)
{
    const double x               = event->position().x();
    const double y               = event->position().y();
    const double dx              = x - lastX_;
    const double dy              = y - lastY_;
    lastX_                       = x;
    lastY_                       = y;

    const units::Elevation workZ = sceneCache_.anchor().elevation;
    if (draggedHandle_)
    {
        const bool shiftHeld = event->modifiers().testFlag(Qt::ShiftModifier);
        const bool altHeld   = event->modifiers().testFlag(Qt::AltModifier);
        const auto snap      = project_.snapshots().load();
        const auto state     = snap ? snap->find(draggedHandle_->corridorId) : nullptr;
        if (!state) return;

        if (draggedHandle_->kind == render::HandleKind::VerticalPvi && dragBeforeVp_)
        {
            vprofile::ProfileSpec next = *dragBeforeVp_;
            if (draggedHandle_->itemIndex < next.vertices.size())
            {
                auto& pvi = next.vertices[draggedHandle_->itemIndex];
                if (shiftHeld)
                {
                    if (const auto xy = cameraRig_.pickWorkPlane(x, y, workZ))
                    {
                        if (const auto st = projectStationOnCorridor(*state, *xy))
                        {
                            pvi.station = *st;
                        }
                    }
                }
                else
                {
                    const auto ray = cameraRig_.camera().rayAt(
                        pixelToNdc(x, y, width(), height()));
                    const geom::Point2 axisXY{
                        draggedHandle_->worldPos.east,
                        draggedHandle_->worldPos.north};
                    if (const auto z = render::intersectVerticalAxis(ray, axisXY))
                    {
                        pvi.elevation = *z;
                    }
                }
                std::sort(next.vertices.begin(), next.vertices.end(),
                          [](const vprofile::VerticalVertex& a, const vprofile::VerticalVertex& b) {
                              return a.station < b.station;
                          });
                project_.document().setVerticalProfile(draggedHandle_->corridorId, next);
                project_.snapshots().publish(project_.document().buildSnapshot());
                emit sceneChanged();
                update();
            }
            return;
        }

        if (dragBeforeXsec_ &&
            draggedHandle_->itemIndex < dragBeforeXsec_->slopeKeys.size())
        {
            crosssection::CrossSectionSpec next = *dragBeforeXsec_;
            auto&                          key  = next.slopeKeys[draggedHandle_->itemIndex];
            if (draggedHandle_->kind == render::HandleKind::SlopeCenter || shiftHeld)
            {
                if (const auto xy = cameraRig_.pickWorkPlane(x, y, workZ))
                {
                    if (const auto st = projectStationOnCorridor(*state, *xy))
                    {
                        key.station = *st;
                    }
                }
            }
            else if (draggedHandle_->leverArm > 1e-3 * metre)
            {
                const auto ray = cameraRig_.camera().rayAt(
                    pixelToNdc(x, y, width(), height()));
                const geom::Point2 axisXY{
                    draggedHandle_->worldPos.east,
                    draggedHandle_->worldPos.north};
                if (const auto zEdge = render::intersectVerticalAxis(ray, axisXY))
                {
                    const units::Elevation refZ = state->verticalProfile ? vprofile::sampleElevation(
                                                                               *state->verticalProfile, key.station, workZ)
                                                                               .elevation :
                                                                           workZ;
                    const double           qRaw =
                        (((*zEdge - refZ) / draggedHandle_->leverArm) * one)
                            .numerical_value_in(one);
                    const units::CrossSlope q = std::clamp(qRaw, -0.15, 0.15) * one;
                    if (draggedHandle_->kind == render::HandleKind::SlopeLeftWing)
                    {
                        key.leftSlope = q;
                        if (!altHeld)
                        {
                            key.rightSlope = -q;
                        }
                    }
                    else if (draggedHandle_->kind == render::HandleKind::SlopeRightWing)
                    {
                        key.rightSlope = q;
                        if (!altHeld)
                        {
                            key.leftSlope = -q;
                        }
                    }
                }
            }
            std::sort(next.slopeKeys.begin(), next.slopeKeys.end(),
                      [](const crosssection::CrossSlopeKey& a, const crosssection::CrossSlopeKey& b) {
                          return a.station < b.station;
                      });
            project_.document().setCrossSection(draggedHandle_->corridorId, next);
            project_.snapshots().publish(project_.document().buildSnapshot());
            emit sceneChanged();
            update();
        }
        if ((draggedHandle_->kind == render::HandleKind::SpanStart ||
             draggedHandle_->kind == render::HandleKind::SpanEnd) &&
            activeRegion_)
        {
            if (const auto xy = cameraRig_.pickWorkPlane(x, y, workZ))
            {
                if (const auto st = projectStationOnCorridor(*state, *xy))
                {
                    if (draggedHandle_->kind == render::HandleKind::SpanStart)
                    {
                        activeRegion_->sStart = *st;
                    }
                    else
                    {
                        activeRegion_->sEnd = *st;
                    }
                    emit sceneChanged();
                    update();
                }
            }
            return;
        }

        return;
    }

    if (leftDragging_)
    {
        if (const auto hit = cameraRig_.pickWorkPlane(x, y, workZ))
        {
            project_.session().updateVertexDrag(*hit);
            emit sceneChanged();
            update();
        }
        return;
    }

    if (event->buttons() == Qt::NoButton)
    {
        const auto snap = project_.snapshots().load();
        const auto hit  = cameraRig_.pickWorkPlane(x, y, workZ);
        if (snap && hit)
        {
            const auto&         cam  = cameraRig_.camera();
            const units::Length vTol = cam.worldTolerance(
                settings_.viewport.vertexPickPx(), static_cast<double>(height()), cam.target);
            const units::Length cTol = cam.worldTolerance(
                settings_.viewport.curvePickPx(), static_cast<double>(height()), cam.target);
            hover_ = render::findClosestHover(*snap, *hit, vTol, cTol);
        }
        else
        {
            hover_.reset();
        }
        update();
        return;
    }

    const render::PointerInput input{
        x, y, dx, dy,
        qtButtonMask(event->buttons()),
        event->modifiers().testFlag(Qt::ShiftModifier),
        event->modifiers().testFlag(Qt::ControlModifier)};
    cameraRig_.onPointerDrag(input);
    update();
}

void ViewportWidget::mouseReleaseEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton && draggedHandle_)
    {
        const doc::CorridorId cid = draggedHandle_->corridorId;
        if (draggedHandle_->kind == render::HandleKind::VerticalPvi && dragBeforeVp_)
        {
            const auto after = project_.document().verticalProfileFor(cid);
            project_.history().execute(
                std::make_unique<doc::SetVerticalProfileCommand>(cid, dragBeforeVp_, after),
                project_.document(),
                project_.snapshots(),
                /*gestureOpen=*/false);
        }
        else if (dragBeforeXsec_)
        {
            const auto after = project_.document().crossSectionFor(cid);
            project_.history().execute(
                std::make_unique<doc::SetCrossSectionCommand>(cid, dragBeforeXsec_, after),
                project_.document(),
                project_.snapshots(),
                /*gestureOpen=*/false);
        }
        draggedHandle_.reset();
        dragBeforeVp_.reset();
        dragBeforeXsec_.reset();
        emit sceneChanged();
        update();
        return;
    }

    if (event->button() == Qt::LeftButton && leftDragging_)
    {
        project_.session().endVertexDrag();
        leftDragging_ = false;
        emit sceneChanged();
        update();
    }
}

void ViewportWidget::wheelEvent(QWheelEvent* event)
{
    const double steps = static_cast<double>(event->angleDelta().y()) / 120.0;
    cameraRig_.onWheel(steps);
    update();
}

void ViewportWidget::keyPressEvent(QKeyEvent* event)
{
    if (event->key() == Qt::Key_1)
    {
        project_.session().dispatch(editor::Action::ToolSelect);
    }
    else if (event->key() == Qt::Key_2)
    {
        project_.session().dispatch(editor::Action::ToolInsert);
    }
    else if (event->key() == Qt::Key_3)
    {
        project_.session().dispatch(editor::Action::ToolDelete);
    }
    else if (event->key() == Qt::Key_Delete)
    {
        project_.session().dispatch(editor::Action::DeleteSelected);
    }
    else if (event->key() == Qt::Key_Escape)
    {
        project_.session().dispatch(editor::Action::Cancel);
    }
    else
    {
        QOpenGLWidget::keyPressEvent(event);
        return;
    }
    emit sceneChanged();
    update();
}

void ViewportWidget::setActiveRegion(std::optional<render::SurfaceRegion> region)
{
    activeRegion_ = std::move(region);
    emit sceneChanged();
    update();
}

} // namespace qt_app
