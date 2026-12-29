// Disposable sandbox starting from an empty corridor (0 vertices).
// Click in Insert mode (2) to append points one by one; switch to Select (1) to drag.
#include <GLFW/glfw3.h>
#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>
#include <mp-units/math.h>

#include <algorithm>
#include <chain2d/chain.hpp>
#include <cmath>
#include <cstddef>
#include <curve2d/project.hpp>
#include <doc/history.hpp>
#include <doc/snapshot.hpp>
#include <editor/session.hpp>
#include <exception>
#include <fit2d/pipeline.hpp>
#include <geom/point.hpp>
#include <io/osm/reader.hpp>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <units/quantity.hpp>
#include <vector>
#include <viewport/camera.hpp>

namespace
{

using mp_units::one;
using mp_units::angular::degree;
using mp_units::angular::radian;
using mp_units::si::metre;

const char* issueText(chain2d::IssueCode code) noexcept
{
    switch (code)
    {
        case chain2d::IssueCode::TooFewVertices:    return "TooFewVertices";
        case chain2d::IssueCode::TransitionOverlap: return "TransitionOverlap (reduce A or increase R)";
        case chain2d::IssueCode::TangentOverlap:    return "TangentOverlap (legs too short for R/A)";
        case chain2d::IssueCode::ZeroRadius:        return "ZeroRadius";
    }
    return "Unknown";
}

viewport::NormalizedScreenPoint toNdc(ImVec2 px, ImVec2 origin, ImVec2 size)
{
    const double x = (2.0 * (px.x - origin.x) / std::max(1.0f, size.x)) - 1.0;
    const double y = 1.0 - (2.0 * (px.y - origin.y) / std::max(1.0f, size.y));
    return viewport::NormalizedScreenPoint{x, y};
}

std::optional<ImVec2> toScreen(
    const viewport::Camera& cam,
    geom::Point3            p,
    ImVec2                  origin,
    ImVec2                  size)
{
    const auto ndc = cam.project(p);
    if (!ndc) return std::nullopt;
    const float sx = origin.x + static_cast<float>(0.5 * (ndc->x + 1.0) * size.x);
    const float sy = origin.y + static_cast<float>(0.5 * (1.0 - ndc->y) * size.y);
    return ImVec2{sx, sy};
}

std::optional<geom::Point2> pickWorkPlane(
    const viewport::Camera& cam,
    ImVec2                  mousePx,
    ImVec2                  origin,
    ImVec2                  size,
    units::Elevation        planeZ)
{
    const viewport::Ray3 ray = cam.rayAt(toNdc(mousePx, origin, size));
    const auto           hit = viewport::intersectHorizontalPlane(ray, planeZ);
    if (!hit) return std::nullopt;
    return geom::Point2{hit->east, hit->north};
}

geom::Point2 snapToGrid(geom::Point2 pt, double stepM) noexcept
{
    const double e =
        (pt.east.quantity_from(units::origin::east) / (1.0 * metre)).numerical_value_in(one);
    const double n =
        (pt.north.quantity_from(units::origin::north) / (1.0 * metre)).numerical_value_in(one);
    return geom::Point2{
        units::origin::east + (std::round(e / stepM) * stepM) * metre,
        units::origin::north + (std::round(n / stepM) * stepM) * metre};
}

} // namespace
int main()
{
    if (!glfwInit()) return 1;
    GLFWwindow* window = glfwCreateWindow(1280, 760, "Coordline Sandbox (empty start)", nullptr, nullptr);
    if (!window) return 1;
    glfwMakeContextCurrent(window);
    glfwSwapInterval(1);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGui_ImplGlfw_InitForOpenGL(window, true);
    ImGui_ImplOpenGL3_Init("#version 130");

    constexpr doc::CorridorId kCorridorId = 1;
    const units::Elevation    kWorkZ      = units::origin::elevation + 0.0 * metre;

    doc::Document      document;
    doc::SnapshotStore store(document.buildSnapshot());
    doc::History       history;

    editor::Session session(document, store, history);
    session.dispatch(editor::Action::ToolInsert);

    float defaultRadiusM        = 80.0f;
    float defaultClothoidM      = 40.0f;
    float combScale             = 1500.0f;
    float combMaxRadiusFraction = 0.85f;
    bool  autoFixConstraints    = false;
    bool  showRefLine           = true;
    bool  showGrid              = true;
    bool  snapToGrid10m         = false;

    // Made-up noisy reference polyline in local meters; not from OSM or any real dataset.
    const std::vector<geom::Point2> fakeRefLine{
        {units::origin::east - 120.0 * metre, units::origin::north - 20.0 * metre},
        {units::origin::east - 65.0 * metre, units::origin::north - 17.0 * metre},
        {units::origin::east - 10.0 * metre, units::origin::north - 22.0 * metre},
        {units::origin::east + 35.0 * metre, units::origin::north - 12.0 * metre},
        {units::origin::east + 68.0 * metre, units::origin::north + 18.0 * metre},
        {units::origin::east + 82.0 * metre, units::origin::north + 62.0 * metre},
        {units::origin::east + 108.0 * metre, units::origin::north + 98.0 * metre},
        {units::origin::east + 155.0 * metre, units::origin::north + 112.0 * metre}};
    char                                         osmPathBuf[512] = "clip.osm.pbf";
    std::shared_ptr<const geo::SpatialReference> sceneLtp;
    std::vector<io::osm::LoadedWay>              loadedWays;
    std::vector<std::vector<geom::Point2>>       wayEnuPoints;
    std::vector<fit2d::PipelineResult>           loadedFits;
    std::vector<curve2d::Bounds>                 wayBounds;
    int                                          selectedWayIdx    = 0;
    int                                          selectedPreset    = 0;
    bool                                         showFittedOverlay = true;
    std::vector<geom::Point2>                    activeRefLine     = fakeRefLine;
    std::string                                  osmStatus         = "Using built-in fake reference line";

    viewport::Camera camera{};
    camera.target = geom::Point3{
        units::origin::east + 0.0 * metre,
        units::origin::north + 0.0 * metre,
        kWorkZ};
    camera.distance        = 500.0 * metre;
    camera.orthoHalfHeight = 150.0 * metre;
    camera.verticalFov     = 45.0 * degree;

    auto focusSelectedWay  = [&](bool recenterCamera) {
        if (wayEnuPoints.empty()) return;
        selectedWayIdx = std::clamp(selectedWayIdx, 0, static_cast<int>(wayEnuPoints.size()) - 1);
        activeRefLine  = wayEnuPoints[static_cast<std::size_t>(selectedWayIdx)];

        if (recenterCamera && !activeRefLine.empty())
        {
            double sumE = 0.0;
            double sumN = 0.0;
            for (const geom::Point2& pt : activeRefLine)
            {
                sumE += (pt.east.quantity_from(units::origin::east) / (1.0 * metre)).numerical_value_in(one);
                sumN += (pt.north.quantity_from(units::origin::north) / (1.0 * metre)).numerical_value_in(one);
            }
            const double inv = 1.0 / static_cast<double>(activeRefLine.size());
            camera.target    = geom::Point3{
                units::origin::east + (sumE * inv) * metre,
                units::origin::north + (sumN * inv) * metre,
                kWorkZ};
        }
    };

    auto fitAllLoadedWays = [&](bool recenterCamera) {
        wayEnuPoints.clear();
        loadedFits.clear();
        wayBounds.clear();
        if (loadedWays.empty()) return;

        const auto* anchorCoords =
            std::get_if<geo::GeographicCoords>(&loadedWays.front().points.front().coords());
        if (!anchorCoords) return;
        sceneLtp = geo::SpatialReference::createLocalTangentPlane(*anchorCoords);

        const auto preset =
            (selectedPreset == 1) ? fit2d::SourcePreset::MobileMapping :
            (selectedPreset == 2) ? fit2d::SourcePreset::Cad :
                                    fit2d::SourcePreset::Osm;
        const fit2d::PipelineSettings cfg = fit2d::presetSettings(preset);

        wayEnuPoints.reserve(loadedWays.size());
        loadedFits.reserve(loadedWays.size());
        wayBounds.reserve(loadedWays.size());
        std::size_t totalSegs = 0;

        for (const io::osm::LoadedWay& way : loadedWays)
        {
            std::vector<geom::Point2> localPts;
            localPts.reserve(way.points.size());
            for (const geo::GeoPoint& gp : way.points)
            {
                if (const auto pt = gp.transform(sceneLtp).toLocalPoint2())
                {
                    localPts.push_back(*pt);
                }
            }
            if (localPts.size() < 2) continue;

            units::East  minE = localPts.front().east;
            units::East  maxE = minE;
            units::North minN = localPts.front().north;
            units::North maxN = minN;
            for (const geom::Point2& pt : localPts)
            {
                minE = std::min(minE, pt.east);
                maxE = std::max(maxE, pt.east);
                minN = std::min(minN, pt.north);
                maxN = std::max(maxN, pt.north);
            }
            wayBounds.push_back(curve2d::Bounds{
                geom::Point2{minE - 20.0 * metre, minN - 20.0 * metre},
                geom::Point2{maxE + 20.0 * metre, maxN + 20.0 * metre}});

            fit2d::PipelineResult res = fit2d::fitPolyline(localPts, cfg);
            totalSegs += res.specs.size();
            wayEnuPoints.push_back(std::move(localPts));
            loadedFits.push_back(std::move(res));
        }

        osmStatus = "Fitted " + std::to_string(wayEnuPoints.size()) +
            " ways -> " + std::to_string(totalSegs) + " segs";
        focusSelectedWay(recenterCamera);
    };

    wayEnuPoints.clear();
    wayEnuPoints.reserve(loadedWays.size());
    for (const io::osm::LoadedWay& way : loadedWays)
    {
        std::vector<geom::Point2> localPts;
        localPts.reserve(way.points.size());
        for (const geo::GeoPoint& gp : way.points)
        {
            if (const auto pt = gp.transform(sceneLtp).toLocalPoint2())
            {
                localPts.push_back(*pt);
            }
        }
        wayEnuPoints.push_back(std::move(localPts));
    }

    while (!glfwWindowShouldClose(window))
    {
        glfwPollEvents();
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();

        ImGuiIO&            io      = ImGui::GetIO();
        editor::OverlayView overlay = session.overlayFor(kCorridorId);

        ImGui::Begin("Step-by-step Sandbox");
        const char* toolName =
            (session.activeTool() == editor::Tool::Select) ? "Select" :
            (session.activeTool() == editor::Tool::Insert) ? "Insert" :
                                                             "Delete";
        ImGui::Text("Tool: %s | Vertices: %zu", toolName, overlay.vertexIds.size());

        if (ImGui::Button("Select (1)")) session.dispatch(editor::Action::ToolSelect);
        ImGui::SameLine();
        if (ImGui::Button("Insert (2)")) session.dispatch(editor::Action::ToolInsert);
        ImGui::SameLine();
        if (ImGui::Button("Delete (3)")) session.dispatch(editor::Action::ToolDelete);

        if (ImGui::Button("Undo")) session.dispatch(editor::Action::Undo);
        ImGui::SameLine();
        if (ImGui::Button("Redo")) session.dispatch(editor::Action::Redo);

        if (ImGui::Checkbox("Auto-fix chain", &autoFixConstraints))
        {
            document.setCompileMode(
                autoFixConstraints ? chain2d::CompileMode::AutoFit : chain2d::CompileMode::Strict);
            store.publish(document.buildSnapshot());
        }
        ImGui::SameLine();
        if (ImGui::Button("Fix chain now"))
        {
            const auto solved = chain2d::solveAutoFit(document.verticesFor(kCorridorId));
            for (const chain2d::Vertex& v : solved)
            {
                document.setVertex(kCorridorId, v);
            }
            store.publish(document.buildSnapshot());
        }
        ImGui::Checkbox("Show reference line", &showRefLine);
        ImGui::Checkbox("Show 10 m grid", &showGrid);
        ImGui::Checkbox("Snap to 10 m grid (or hold Ctrl)", &snapToGrid10m);

        ImGui::Separator();
        ImGui::InputText("OSM file", osmPathBuf, sizeof(osmPathBuf));
        if (ImGui::Button("Load OSM"))
        {
            try
            {
                loadedWays     = io::osm::splitAtSharedNodes(io::osm::loadHighwayWays(osmPathBuf));
                selectedWayIdx = 0;
                if (loadedWays.empty())
                {
                    loadedFits.clear();
                    wayBounds.clear();
                    osmStatus = "No highway ways found";
                }
                else
                {
                    fitAllLoadedWays(true);
                }
            }
            catch (const std::exception& ex)
            {
                osmStatus = std::string("Load failed: ") + ex.what();
            }
        }
        ImGui::SameLine();
        ImGui::Checkbox("Show fitted OSM", &showFittedOverlay);
        ImGui::TextDisabled("%s", osmStatus.c_str());

        if (!loadedWays.empty())
        {
            const int maxWay = static_cast<int>(loadedWays.size()) - 1;
            if (ImGui::SliderInt("Way index", &selectedWayIdx, 0, maxWay))
            {
                focusSelectedWay(true);
            }
            const char* presetNames[] = {"OSM", "MobileMapping", "CAD"};
            if (ImGui::Combo("Fit preset", &selectedPreset, presetNames, 3))
            {
                fitAllLoadedWays(false);
            }
            const auto  idx = static_cast<std::size_t>(selectedWayIdx);
            const auto& w   = loadedWays[idx];
            const auto& fit = loadedFits[idx];
            ImGui::Text(
                "Way %lld (%s, %zu pts) -> %zu segs | max %.2f m | RMS %.2f m",
                static_cast<long long>(w.wayId),
                w.highway.c_str(),
                w.points.size(),
                fit.specs.size(),
                (fit.maxError / (1.0 * metre)).numerical_value_in(one),
                (fit.rmsError / (1.0 * metre)).numerical_value_in(one));
            for (std::size_t sIdx = 0; sIdx != fit.specs.size(); ++sIdx)
            {
                const fit2d::ElementSpec& sp   = fit.specs[sIdx];
                const double              lenM = (sp.length / (1.0 * metre)).numerical_value_in(one);
                const double              k0   = (sp.startCurvature / (radian / metre)).numerical_value_in(one);
                const double              k1   = (sp.endCurvature / (radian / metre)).numerical_value_in(one);

                if (sp.kind == fit2d::SegmentKind::Line)
                {
                    ImGui::TextColored(
                        ImVec4(0.67f, 0.84f, 1.00f, 1.0f),
                        "  %2zu: Line     %7.2f m", sIdx, lenM);
                }
                else if (sp.kind == fit2d::SegmentKind::Arc)
                {
                    const double rM = (std::abs(k0) > 1e-9) ? (1.0 / std::abs(k0)) : 0.0;
                    ImGui::TextColored(
                        ImVec4(0.35f, 0.92f, 0.82f, 1.0f),
                        "  %2zu: Arc      %7.2f m  R = %7.1f m (%s)",
                        sIdx, lenM, rM, (k0 >= 0.0) ? "L" : "R");
                }
                else
                {
                    const double dk = (lenM > 1e-6) ? std::abs((k1 - k0) / lenM) : 0.0;
                    const double aM = (dk > 1e-12) ? (1.0 / std::sqrt(dk)) : 0.0;
                    ImGui::TextColored(
                        ImVec4(1.00f, 0.75f, 0.35f, 1.0f),
                        "  %2zu: Clothoid %7.2f m  A = %7.1f m", sIdx, lenM, aM);
                }
            }
        }

        ImGui::Separator();
        ImGui::DragFloat("New PI Radius (m)", &defaultRadiusM, 1.0f, 5.0f, 1000.0f);
        ImGui::DragFloat("New PI Clothoid A (m)", &defaultClothoidM, 1.0f, 0.0f, 500.0f);
        ImGui::DragFloat("Comb scale", &combScale, 25.0f, 100.0f, 10000.0f);
        ImGui::DragFloat("Comb max fraction of R", &combMaxRadiusFraction, 0.01f, 0.0f, 1.0f);

        if (const auto sel = session.selection(); sel && sel->vertexId)
        {
            if (const auto v = document.findVertex(sel->corridorId, *sel->vertexId))
            {
                float r      = static_cast<float>((v->radius / (1.0 * metre)).numerical_value_in(one));
                float a      = static_cast<float>((v->parameter / (1.0 * metre)).numerical_value_in(one));
                bool  locked = v->locked;
                ImGui::Separator();
                ImGui::Text("Selected PI ID: %llu", static_cast<unsigned long long>(v->id));
                if (ImGui::DragFloat("Radius (m)", &r, 1.0f, 5.0f, 1000.0f))
                {
                    session.setSelectedRadius(static_cast<double>(r) * metre);
                }
                if (ImGui::DragFloat("Clothoid A (m)", &a, 1.0f, 0.0f, 500.0f))
                {
                    session.setSelectedParameter(static_cast<double>(a) * metre);
                }
                if (ImGui::Checkbox("Locked", &locked))
                {
                    session.setSelectedLocked(locked);
                }

                const auto  verts  = document.verticesFor(sel->corridorId);
                std::size_t selIdx = verts.size();
                for (std::size_t k = 0; k != verts.size(); ++k)
                {
                    if (verts[k].id == v->id) selIdx = k;
                }
                if (selIdx != 0 && selIdx + 1 != verts.size() && selIdx != verts.size())
                {
                    if (ImGui::Button("Set Apex A"))
                    {
                        if (const auto apexA = chain2d::apexParameterFor(verts, selIdx))
                        {
                            session.setSelectedParameter(*apexA);
                        }
                    }
                }
            }
        }

        overlay = session.overlayFor(kCorridorId);
        for (const chain2d::Issue& issue : overlay.issues)
        {
            ImGui::TextColored(ImVec4(1.0f, 0.35f, 0.35f, 1.0f),
                               "PI #%zu: %s", issue.vertexIndex, issueText(issue.code));
        }

        ImGui::Separator();
        ImGui::TextColored(ImVec4(0.92f, 0.92f, 0.92f, 1.0f), "Straight");
        ImGui::SameLine();
        ImGui::TextColored(ImVec4(1.00f, 0.61f, 0.20f, 1.0f), "Clothoid");
        ImGui::SameLine();
        ImGui::TextColored(ImVec4(0.35f, 0.88f, 0.51f, 1.0f), "Arc");

        const auto inspectorSnap  = store.load();
        const auto inspectorState = inspectorSnap->find(kCorridorId);
        if (inspectorState && inspectorState->compiled && overlay.issues.empty())
        {
            double      totalM = 0.0;
            const auto& elems  = inspectorState->compiled->elements;
            for (std::size_t idx = 0; idx != elems.size(); ++idx)
            {
                const curve2d::Element& el    = elems[idx];
                const bool              hasDk = mp_units::abs(el.curvatureRate) > 1e-12 * (radian / (metre * metre));
                const bool              hasK  = mp_units::abs(el.startCurvature) > 1e-12 * (radian / metre);

                const char*  name             = hasDk ? "Clothoid" : (hasK ? "Arc     " : "Straight");
                const ImVec4 col              = hasDk ? ImVec4(1.00f, 0.61f, 0.20f, 1.0f) : (hasK ? ImVec4(0.35f, 0.88f, 0.51f, 1.0f) : ImVec4(0.92f, 0.92f, 0.92f, 1.0f));
                const double lenM             = (el.length / (1.0 * metre)).numerical_value_in(one);
                totalM += lenM;
                ImGui::TextColored(col, "%2zu: %s  %7.2f m", idx, name, lenM);
            }
            ImGui::Text("Total: %.2f m", totalM);

            if (showRefLine && !elems.empty() && !activeRefLine.empty())
            {
                double              maxErrM = 0.0;
                double              sumSqM  = 0.0;
                std::size_t         matched = 0;
                const units::Length noLimit = std::numeric_limits<double>::infinity() * metre;

                for (const geom::Point2& refPt : activeRefLine)
                {
                    const auto hit = curve2d::pickNearest(
                        elems, inspectorState->compiled->bounds, refPt, noLimit);
                    if (!hit) continue;
                    const double dM = (hit->distance / (1.0 * metre)).numerical_value_in(one);
                    maxErrM         = std::max(maxErrM, dM);
                    sumSqM += dM * dM;
                    ++matched;
                }

                if (matched != 0)
                {
                    const double rmsM = std::sqrt(sumSqM / static_cast<double>(matched));
                    ImGui::Text("Ref fit (%zu pts): max %.2f m | RMS %.2f m", matched, maxErrM, rmsM);
                }
            }
        }
        ImGui::End();
        const ImVec2 viewOrigin{0.0f, 0.0f};
        const ImVec2 viewSize = io.DisplaySize;
        camera.aspectRatio    = static_cast<double>(std::max(1.0f, viewSize.x)) /
            static_cast<double>(std::max(1.0f, viewSize.y));

        const units::Length vTol     = camera.worldTolerance(10.0, viewSize.y, camera.target);
        const units::Length cTol     = camera.worldTolerance(8.0, viewSize.y, camera.target);
        const auto          planeHit = pickWorkPlane(camera, io.MousePos, viewOrigin, viewSize, kWorkZ);

        if (ImGui::IsKeyPressed(ImGuiKey_1)) session.dispatch(editor::Action::ToolSelect);
        if (ImGui::IsKeyPressed(ImGuiKey_2)) session.dispatch(editor::Action::ToolInsert);
        if (ImGui::IsKeyPressed(ImGuiKey_3)) session.dispatch(editor::Action::ToolDelete);
        if (ImGui::IsKeyPressed(ImGuiKey_L)) session.dispatch(editor::Action::ToggleLockSelected);
        if (ImGui::IsKeyPressed(ImGuiKey_Delete)) session.dispatch(editor::Action::DeleteSelected);
        if (ImGui::IsKeyPressed(ImGuiKey_Escape)) session.dispatch(editor::Action::Cancel);
        if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_Z))
        {
            session.dispatch(io.KeyShift ? editor::Action::Redo : editor::Action::Undo);
        }

        if (!io.WantCaptureMouse && planeHit)
        {
            const bool         activeSnap = snapToGrid10m || io.KeyCtrl;
            const geom::Point2 editPt     = activeSnap ? snapToGrid(*planeHit, 10.0) : *planeHit;

            if (ImGui::IsMouseClicked(ImGuiMouseButton_Left))
            {
                session.onPrimaryPress(
                    editPt, vTol, cTol,
                    static_cast<double>(defaultRadiusM) * metre,
                    static_cast<double>(defaultClothoidM) * metre);
            }
            if (ImGui::IsMouseDragging(ImGuiMouseButton_Left))
            {
                session.updateVertexDrag(editPt);
            }
            if (ImGui::IsMouseReleased(ImGuiMouseButton_Left))
            {
                session.endVertexDrag();
            }
            if (ImGui::IsMouseDragging(ImGuiMouseButton_Right))
            {
                const units::Length scale = camera.worldTolerance(1.0, viewSize.y, camera.target);
                camera.target             = camera.target + geom::Vector3<units::Length>{-static_cast<double>(io.MouseDelta.x) * scale, static_cast<double>(io.MouseDelta.y) * scale, 0.0 * metre};
            }
            if (std::abs(io.MouseWheel) > 0.0f)
            {
                const double zoom      = std::pow(0.88, static_cast<double>(io.MouseWheel));
                camera.orthoHalfHeight = std::clamp(camera.orthoHalfHeight * zoom, 10.0 * metre, 5000.0 * metre);
            }
        }

        overlay          = session.overlayFor(kCorridorId);
        ImDrawList* draw = ImGui::GetBackgroundDrawList();

        if (showGrid)
        {
            constexpr double kStepM      = 10.0;
            constexpr double kMajorStepM = 50.0;
            const double     pxPerMeter =
                (1.0 * metre / camera.worldTolerance(1.0, viewSize.y, camera.target)).numerical_value_in(one);

            if (kStepM * pxPerMeter >= 4.0)
            {
                const auto c0 = pickWorkPlane(camera, viewOrigin, viewOrigin, viewSize, kWorkZ);
                const auto c1 = pickWorkPlane(
                    camera, ImVec2{viewOrigin.x + viewSize.x, viewOrigin.y}, viewOrigin, viewSize, kWorkZ);
                const auto c2 = pickWorkPlane(
                    camera, ImVec2{viewOrigin.x, viewOrigin.y + viewSize.y}, viewOrigin, viewSize, kWorkZ);
                const auto c3 = pickWorkPlane(
                    camera, ImVec2{viewOrigin.x + viewSize.x, viewOrigin.y + viewSize.y}, viewOrigin, viewSize, kWorkZ);

                if (c0 && c1 && c2 && c3)
                {
                    auto toEastM = [](units::East e) noexcept {
                        return (e.quantity_from(units::origin::east) / (1.0 * metre)).numerical_value_in(one);
                    };
                    auto toNorthM = [](units::North n) noexcept {
                        return (n.quantity_from(units::origin::north) / (1.0 * metre)).numerical_value_in(one);
                    };

                    const double minE = std::min({toEastM(c0->east), toEastM(c1->east), toEastM(c2->east), toEastM(c3->east)});
                    const double maxE = std::max({toEastM(c0->east), toEastM(c1->east), toEastM(c2->east), toEastM(c3->east)});
                    const double minN = std::min({toNorthM(c0->north), toNorthM(c1->north), toNorthM(c2->north), toNorthM(c3->north)});
                    const double maxN = std::max({toNorthM(c0->north), toNorthM(c1->north), toNorthM(c2->north), toNorthM(c3->north)});

                    const auto eStart = static_cast<long long>(std::floor(minE / kStepM));
                    const auto eEnd   = static_cast<long long>(std::ceil(maxE / kStepM));
                    const auto nStart = static_cast<long long>(std::floor(minN / kStepM));
                    const auto nEnd   = static_cast<long long>(std::ceil(maxN / kStepM));

                    auto gridColor    = [&](long long index) noexcept -> ImU32 {
                        if (index == 0) return IM_COL32(115, 145, 185, 120);
                        const double posM = static_cast<double>(index) * kStepM;
                        if (std::abs(std::remainder(posM, kMajorStepM)) < 1e-6)
                        {
                            return IM_COL32(85, 90, 102, 110);
                        }
                        return IM_COL32(55, 58, 66, 85);
                    };

                    for (long long i = eStart; i <= eEnd; ++i)
                    {
                        const units::East e  = units::origin::east + (static_cast<double>(i) * kStepM) * metre;
                        const auto        p0 = toScreen(camera, {e, units::origin::north + minN * metre, kWorkZ}, viewOrigin, viewSize);
                        const auto        p1 = toScreen(camera, {e, units::origin::north + maxN * metre, kWorkZ}, viewOrigin, viewSize);
                        if (p0 && p1) draw->AddLine(*p0, *p1, gridColor(i), 1.0f);
                    }

                    for (long long j = nStart; j <= nEnd; ++j)
                    {
                        const units::North n  = units::origin::north + (static_cast<double>(j) * kStepM) * metre;
                        const auto         p0 = toScreen(camera, {units::origin::east + minE * metre, n, kWorkZ}, viewOrigin, viewSize);
                        const auto         p1 = toScreen(camera, {units::origin::east + maxE * metre, n, kWorkZ}, viewOrigin, viewSize);
                        if (p0 && p1) draw->AddLine(*p0, *p1, gridColor(j), 1.0f);
                    }
                }
            }
        }
        bool            hasViewBounds = false;
        curve2d::Bounds viewBounds{};
        {
            const auto v0 = pickWorkPlane(camera, viewOrigin, viewOrigin, viewSize, kWorkZ);
            const auto v1 = pickWorkPlane(
                camera, ImVec2{viewOrigin.x + viewSize.x, viewOrigin.y}, viewOrigin, viewSize, kWorkZ);
            const auto v2 = pickWorkPlane(
                camera, ImVec2{viewOrigin.x, viewOrigin.y + viewSize.y}, viewOrigin, viewSize, kWorkZ);
            const auto v3 = pickWorkPlane(
                camera, ImVec2{viewOrigin.x + viewSize.x, viewOrigin.y + viewSize.y}, viewOrigin, viewSize, kWorkZ);
            if (v0 && v1 && v2 && v3)
            {
                hasViewBounds  = true;
                viewBounds.min = geom::Point2{
                    std::min({v0->east, v1->east, v2->east, v3->east}),
                    std::min({v0->north, v1->north, v2->north, v3->north})};
                viewBounds.max = geom::Point2{
                    std::max({v0->east, v1->east, v2->east, v3->east}),
                    std::max({v0->north, v1->north, v2->north, v3->north})};
            }
        }

        auto isWayVisible = [&](std::size_t wIdx) noexcept {
            if (!hasViewBounds || wIdx >= wayBounds.size()) return true;
            const curve2d::Bounds& b = wayBounds[wIdx];
            const bool             separated =
                (b.max.east < viewBounds.min.east) ||
                (b.min.east > viewBounds.max.east) ||
                (b.max.north < viewBounds.min.north) ||
                (b.min.north > viewBounds.max.north);
            return !separated;
        };

        if (showRefLine)
        {
            if (!wayEnuPoints.empty())
            {
                for (std::size_t wIdx = 0; wIdx != wayEnuPoints.size(); ++wIdx)
                {
                    if (!isWayVisible(wIdx)) continue;
                    const auto& pts = wayEnuPoints[wIdx];
                    if (pts.size() <= 1) continue;
                    const bool  isCurrent = (static_cast<int>(wIdx) == selectedWayIdx);
                    const ImU32 refCol    = isCurrent ? IM_COL32(215, 130, 255, 190) : IM_COL32(150, 95, 185, 70);
                    const float width     = isCurrent ? 1.8f : 1.0f;
                    for (std::size_t idx = 0; idx + 1 != pts.size(); ++idx)
                    {
                        const auto p0 = toScreen(camera, {pts[idx].east, pts[idx].north, kWorkZ}, viewOrigin, viewSize);
                        const auto p1 = toScreen(camera, {pts[idx + 1].east, pts[idx + 1].north, kWorkZ}, viewOrigin, viewSize);
                        if (p0 && p1) draw->AddLine(*p0, *p1, refCol, width);
                    }
                }
            }
            else if (activeRefLine.size() > 1)
            {
                const ImU32 refCol = IM_COL32(215, 130, 255, 150);
                for (std::size_t idx = 0; idx + 1 != activeRefLine.size(); ++idx)
                {
                    const auto p0 = toScreen(camera, {activeRefLine[idx].east, activeRefLine[idx].north, kWorkZ}, viewOrigin, viewSize);
                    const auto p1 = toScreen(camera, {activeRefLine[idx + 1].east, activeRefLine[idx + 1].north, kWorkZ}, viewOrigin, viewSize);
                    if (p0 && p1) draw->AddLine(*p0, *p1, refCol, 1.5f);
                }
                for (std::size_t idx = 0; idx != activeRefLine.size(); ++idx)
                {
                    const geom::Point3 p3{activeRefLine[idx].east, activeRefLine[idx].north, kWorkZ};
                    if (const auto sp = toScreen(camera, p3, viewOrigin, viewSize))
                    {
                        draw->AddCircle(*sp, 3.0f, refCol);
                    }
                }
            }
        }

        if (showFittedOverlay && !loadedFits.empty())
        {
            for (std::size_t wIdx = 0; wIdx != loadedFits.size(); ++wIdx)
            {
                if (!isWayVisible(wIdx)) continue;
                const bool     isCurrent = (static_cast<int>(wIdx) == selectedWayIdx);
                const unsigned alpha     = isCurrent ? 225u : 110u;
                const float    width     = isCurrent ? 2.5f : 1.4f;
                for (const curve2d::Element& el : loadedFits[wIdx].elements)
                {
                    const bool    hasDk     = mp_units::abs(el.curvatureRate) > 1e-12 * (radian / (metre * metre));
                    const bool    hasK      = mp_units::abs(el.startCurvature) > 1e-12 * (radian / metre);
                    const ImU32   fitCol    = hasDk ? IM_COL32(255, 190, 90, alpha) : (hasK ? IM_COL32(90, 235, 210, alpha) : IM_COL32(170, 215, 255, alpha));
                    constexpr int kFitSteps = 16;
                    for (int s = 0; s != kFitSteps; ++s)
                    {
                        const auto a  = el.evaluate((static_cast<double>(s) / kFitSteps) * el.length);
                        const auto b  = el.evaluate((static_cast<double>(s + 1) / kFitSteps) * el.length);
                        const auto sa = toScreen(camera, {a.frame.origin.east, a.frame.origin.north, kWorkZ}, viewOrigin, viewSize);
                        const auto sb = toScreen(camera, {b.frame.origin.east, b.frame.origin.north, kWorkZ}, viewOrigin, viewSize);
                        if (sa && sb) draw->AddLine(*sa, *sb, fitCol, width);
                    }
                }
            }
        }
        if (overlay.controlPolygon.size() > 1)
        {
            for (std::size_t idx = 0; idx + 1 != overlay.controlPolygon.size(); ++idx)
            {
                const geom::Point3 a3{overlay.controlPolygon[idx].east, overlay.controlPolygon[idx].north, kWorkZ};
                const geom::Point3 b3{overlay.controlPolygon[idx + 1].east, overlay.controlPolygon[idx + 1].north, kWorkZ};
                const auto         p0 = toScreen(camera, a3, viewOrigin, viewSize);
                const auto         p1 = toScreen(camera, b3, viewOrigin, viewSize);
                if (p0 && p1) draw->AddLine(*p0, *p1, IM_COL32(125, 125, 125, 180), 1.0f);
            }
        }

        const auto snap  = store.load();
        const auto state = snap->find(kCorridorId);
        if (state && state->compiled && overlay.issues.empty())
        {
            const auto& elems = state->compiled->elements;

            auto kindOf       = [](const curve2d::Element& el) noexcept {
                const bool hasDk = mp_units::abs(el.curvatureRate) > 1e-12 * (radian / (metre * metre));
                if (hasDk) return 2;
                const bool hasK = mp_units::abs(el.startCurvature) > 1e-12 * (radian / metre);
                return hasK ? 1 : 0;
            };

            auto segmentColor = [](int kind) noexcept -> ImU32 {
                if (kind == 2) return IM_COL32(255, 155, 50, 255);
                if (kind == 1) return IM_COL32(90, 225, 130, 255);
                return IM_COL32(235, 235, 235, 255);
            };

            auto joinLabel = [&](const curve2d::Element& prev, const curve2d::Element& next) noexcept -> const char* {
                const int prevKind = kindOf(prev);
                const int nextKind = kindOf(next);
                if (prevKind == 0 && nextKind == 2) return "TS";
                if (prevKind == 2 && nextKind == 1) return "SC";
                if (prevKind == 1 && nextKind == 2) return "CS";
                if (prevKind == 2 && nextKind == 0) return "ST";
                if (prevKind == 0 && nextKind == 1) return "TC";
                if (prevKind == 1 && nextKind == 0) return "CT";
                if (prevKind == 2 && nextKind == 2)
                {
                    const double dkPrev = (prev.curvatureRate / (radian / (metre * metre))).numerical_value_in(one);
                    const double dkNext = (next.curvatureRate / (radian / (metre * metre))).numerical_value_in(one);
                    return (dkPrev * dkNext > 0.0) ? "SS" : "CC";
                }
                return "CC";
            };

            auto drawTick = [&](const curve2d::Sample& smp, const char* label) {
                const units::Length halfTick = camera.worldTolerance(8.0, viewSize.y, camera.target);
                const geom::Point2  pA       = smp.frame.origin + (-halfTick) * smp.frame.left;
                const geom::Point2  pB       = smp.frame.origin + halfTick * smp.frame.left;
                const auto          sA       = toScreen(camera, {pA.east, pA.north, kWorkZ}, viewOrigin, viewSize);
                const auto          sB       = toScreen(camera, {pB.east, pB.north, kWorkZ}, viewOrigin, viewSize);
                if (sA && sB)
                {
                    draw->AddLine(*sA, *sB, IM_COL32(255, 220, 90, 230), 1.5f);
                    draw->AddText(ImVec2{sB->x + 3.0f, sB->y - 6.0f}, IM_COL32(255, 220, 90, 230), label);
                }
            };

            for (std::size_t idx = 0; idx != elems.size(); ++idx)
            {
                const curve2d::Element& el     = elems[idx];
                const int               kind   = kindOf(el);
                const ImU32             color  = segmentColor(kind);
                constexpr int           kSteps = 24;

                for (int s = 0; s != kSteps; ++s)
                {
                    const auto a  = el.evaluate((static_cast<double>(s) / kSteps) * el.length);
                    const auto b  = el.evaluate((static_cast<double>(s + 1) / kSteps) * el.length);
                    const auto sa = toScreen(camera, {a.frame.origin.east, a.frame.origin.north, kWorkZ}, viewOrigin, viewSize);
                    const auto sb = toScreen(camera, {b.frame.origin.east, b.frame.origin.north, kWorkZ}, viewOrigin, viewSize);
                    if (sa && sb) draw->AddLine(*sa, *sb, color, 3.0f);

                    const double k           = (a.curvature / (radian / metre)).numerical_value_in(one);
                    double       combOffsetM = k * static_cast<double>(combScale);
                    bool         clamped     = false;
                    if (combMaxRadiusFraction > 0.0f && std::abs(k) > 1e-9)
                    {
                        const double limitM = static_cast<double>(combMaxRadiusFraction) / std::abs(k);
                        if (std::abs(combOffsetM) > limitM)
                        {
                            combOffsetM = std::copysign(limitM, combOffsetM);
                            clamped     = true;
                        }
                    }
                    const geom::Point2 tip2    = a.frame.origin + (combOffsetM * metre) * a.frame.left;
                    const auto         st      = toScreen(camera, {tip2.east, tip2.north, kWorkZ}, viewOrigin, viewSize);
                    const ImU32        combCol = clamped ? IM_COL32(255, 110, 110, 170) : IM_COL32(80, 190, 255, 130);
                    if (sa && st) draw->AddLine(*sa, *st, combCol, 1.0f);
                }

                if (idx != 0)
                {
                    drawTick(el.evaluate(0.0 * metre), joinLabel(elems[idx - 1], el));
                }
            }
        }

        for (std::size_t idx = 0; idx != overlay.vertexIds.size(); ++idx)
        {
            const bool         selected = session.selection() && session.selection()->vertexId == overlay.vertexIds[idx];
            const ImU32        color    = selected ? IM_COL32(255, 200, 60, 255) : IM_COL32(100, 220, 120, 255);
            const geom::Point3 p3{overlay.controlPolygon[idx].east, overlay.controlPolygon[idx].north, kWorkZ};
            if (const auto sp = toScreen(camera, p3, viewOrigin, viewSize))
            {
                draw->AddCircleFilled(*sp, 6.0f, color);
            }
        }

        ImGui::Render();
        int fbW = 0, fbH = 0;
        glfwGetFramebufferSize(window, &fbW, &fbH);
        glViewport(0, 0, fbW, fbH);
        glClearColor(0.10f, 0.11f, 0.13f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        glfwSwapBuffers(window);
    }

    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    glfwDestroyWindow(window);
    glfwTerminate();
    return 0;
}
