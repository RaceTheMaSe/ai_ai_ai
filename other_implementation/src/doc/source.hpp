#pragma once
#include <cstddef>
#include <cstdint>
#include <span>
#include <variant>
#include <vector>

#include <chain2d/chain.hpp>
#include <chain2d/vertex.hpp>
#include <fit2d/pipeline.hpp>
#include <geom/point.hpp>
#include <units/quantity.hpp>

namespace doc {

struct PiChain {
    std::vector<chain2d::Vertex> vertices;
};

struct ElementChain {
    geom::Point2 startOrigin{};
    units::Heading startHeading{};
    std::vector<fit2d::ElementSpec> specs;
};

using CorridorSource = std::variant<PiChain, ElementChain>;

enum class SeamContinuity : std::uint8_t {
    G1, // position + tangent match, curvature jumps across seam
    G2  // position + tangent + curvature match across seam
};

// Materializes an intrinsic ElementChain into chain2d::Compiled (elements, bounds, origins)
// and returns per-interior-seam continuity flags (size == max(0, specs.size() - 1)).
chain2d::Compiled compileElementChain(
    const ElementChain& chain,
    units::Length boundsMargin,
    std::vector<SeamContinuity>* outSeams = nullptr);

// Dispatches either PiChain or ElementChain into the unified Compiled representation.
chain2d::Compiled compileSource(
    const CorridorSource& source,
    units::Length boundsMargin,
    chain2d::CompileMode piMode = chain2d::CompileMode::Strict,
    std::vector<SeamContinuity>* outSeams = nullptr);

} // namespace doc
