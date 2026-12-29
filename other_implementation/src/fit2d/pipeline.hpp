#pragma once
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include <curve2d/element.hpp>
#include <geom/point.hpp>
#include <units/quantity.hpp>

namespace fit2d {

enum class SourcePreset : std::uint8_t {
    Osm,
    MobileMapping,
    Cad
};

enum class SegmentKind : std::uint8_t {
    Line,
    Arc,
    Clothoid
};

struct ElementSpec {
    SegmentKind kind = SegmentKind::Line;
    units::Length length{};
    units::Curvature startCurvature{};
    units::Curvature endCurvature{};
};

struct PipelineSettings {
    units::Length resampleStep{};         // uniform arc-length spacing ds
    units::Length windowHalfWidth{};      // half-width W for local circle curvature fit
    units::Length noiseBudget{};          // lateral tolerance epsilon for pruning phantom clothoids
    units::Curvature lineThreshold{};     // |k| <= lineThreshold snaps to Line (k = 0)
    units::Curvature plateauTolerance{};  // max |k| spread inside one flat Arc plateau
    units::Length minClothoidLength{};    // ramps shorter than this collapse into Line/Arc
    units::Length clothoidPenalty{};      // score penalty per Clothoid (favors Line/Arc inside noise)
    units::Length arcPenalty{};           // score penalty per Arc (merges near-equal arcs)
    bool multiPass = true;                // sweeps W across {0.75, 1.0, 1.4} * windowHalfWidth
};

struct PipelineResult {
    geom::Point2 startOrigin{};
    units::Heading startHeading{};
    std::vector<ElementSpec> specs;
    std::vector<curve2d::Element> elements;
    units::Length maxError{};
    units::Length rmsError{};
    units::Length usedWindowHalfWidth{};
    std::size_t passesEvaluated = 0;
};

PipelineSettings presetSettings(SourcePreset preset);

// Chains intrinsic specs forward from (startOrigin, startHeading) with exact G1 continuity.
std::vector<curve2d::Element> materializeElements(
    geom::Point2 startOrigin,
    units::Heading startHeading,
    std::span<const ElementSpec> specs,
    units::Length boundsMargin);

// Segments raw 2D points into Line / Arc / Clothoid specs and picks the best candidate pass.
PipelineResult fitPolyline(
    std::span<const geom::Point2> rawPoints,
    const PipelineSettings& settings);

} // namespace fit2d
