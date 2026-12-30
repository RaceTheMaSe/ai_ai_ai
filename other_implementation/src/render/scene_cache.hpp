#pragma once
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <tuple>
#include <unordered_map>
#include <vector>

#include <app/project.hpp>
#include <config/registry.hpp>
#include <doc/snapshot.hpp>
#include <fit2d/pipeline.hpp>
#include <geom/point.hpp>
#include <render/camera_rig.hpp>

namespace render {

// Anchor-relative vertex ready for direct GPU upload (OpenGL / Vulkan / Metal).
struct RenderVertex {
    float x = 0.0f; // Local East offset from SceneCache::anchor() [m]
    float y = 0.0f; // Local North offset from SceneCache::anchor() [m]
    float z = 0.0f; // Local Up offset (0 in Plan2D; z(s) in 3D profile mode) [m]
    std::uint32_t rgba = 0xffffffffu;
};

// Cached draw primitives for one corridor (German: "Achse"; OpenDRIVE: <road>)
// or one read-only reference layer (GIS vector layer / CAD Xref).
struct CorridorMesh {
    std::uint64_t uploadVersion = 0;
    std::vector<RenderVertex> lineSegments;    // Pairs of endpoints (GL_LINES)
    std::vector<RenderVertex> ribbonTriangles; // Reserved for 3D lane strip (GL_TRIANGLES)
};

// Result of hovering the cursor near a PI corner vertex or compiled curve sample.
struct HoverFeedback {
    bool isVertex = false;
    doc::CorridorId corridorId = 0;
    chain2d::VertexId vertexId = 0;
    geom::Point2 point{};
};
// Generates decade-adaptive grid lines (0.1 m / 1 m / 10 m / 100 m / 1000 m steps)
// on plane z = 0 using colors and spacing thresholds from `settings`.
std::vector<RenderVertex> buildGridLines(
    const CameraRig& rig,
    double viewportHeightPx,
    geom::Point3 anchor,
    const config::SettingsRegistry& settings);

// Finds the closest PI corner vertex or compiled alignment point within pixel tolerances.
std::optional<HoverFeedback> findClosestHover(
    const doc::Snapshot& snapshot,
    geom::Point2 cursorWorld,
    units::Length vertexTol,
    units::Length curveTol);

// Builds zoom-scaled diamond highlight lines for the active hover target.
std::vector<RenderVertex> buildHoverLines(
    const std::optional<HoverFeedback>& hover,
    geom::Point3 anchor,
    double metresPerPixel,
    const config::SettingsRegistry& settings);

// Retained scene builder decoupled from any graphics API or windowing toolkit.
class SceneCache {
public:
    void setAnchor(geom::Point3 anchor) noexcept;
    geom::Point3 anchor() const noexcept { return anchor_; }

    bool sync(
        const doc::Snapshot& snapshot,
        const config::SettingsRegistry& settings,
        double metresPerPixel = 0.25);

    bool syncReferenceLayers(
        std::span<const app::ReferenceLayer> layers,
        const config::SettingsRegistry& settings);

    const std::unordered_map<doc::CorridorId, CorridorMesh>& corridors() const noexcept {
        return corridors_;
    }
    const std::unordered_map<app::LayerId, CorridorMesh>& referenceLayers() const noexcept {
        return refLayers_;
    }

private:
    using LayerSig = std::tuple<app::LayerId, bool, std::size_t, fit2d::SourcePreset>;

    geom::Point3 anchor_{};
    doc::RevisionId syncedRevision_ = 0;
    double lastMetresPerPixel_ = 0.0;
    std::uint64_t nextVersion_ = 1;
    std::unordered_map<doc::CorridorId, CorridorMesh> corridors_;
    std::unordered_map<app::LayerId, CorridorMesh> refLayers_;
    std::vector<LayerSig> refSignature_;
};

} // namespace render
