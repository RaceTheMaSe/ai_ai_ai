#pragma once
#include <cstddef>
#include <optional>
#include <vector>

#include <fit2d/pipeline.hpp>
#include <geom/point.hpp>
#include <units/quantity.hpp>

namespace fit2d {

// Requested or achieved geometric continuity across both ends of a connector bridge.
// Equivalent domain terms:
// - Civil / German RAL-RAA: "Stetigkeitsgrad" (G1 = Richtungsstetigkeit, G2 = Krümmungsstetigkeit)
// - CAD / Splines: tangent continuity (G1) vs curvature continuity (G2)
enum class BridgeContinuity : std::uint8_t {
    G1, // Position + tangent heading match at both boundaries; curvature may step
    G2  // Position + tangent heading + signed curvature match at both boundaries
};

// Diagnostic outcome of bridgeBoundaryStates.
enum class BridgeStatus : std::uint8_t {
    Connected,          // Valid connector emitted (check achievedContinuity for G1 vs G2)
    OverlappingEnds,    // Target lies behind the start frame with nearly aligned heading
    DegenerateInput,    // Non-finite inputs or unresolvable geometry
    NoConvergence       // G2 3-clothoid Newton solver did not converge (and fallback disabled)
};

// Oriented boundary state with signed curvature at one end of an alignment chain.
// Equivalent domain terms:
// - Civil / Survey: station frame ("Zwangspunkt": Lage, Richtungswinkel, Krümmung)
// - OpenDRIVE: start or end pose of a <planView> <geometry> chain
struct BoundaryState {
    geom::Point2 origin{};
    units::Heading heading{};
    units::Curvature curvature{};
};

// Configurable tolerances and fallback behavior for bridgeBoundaryStates.
struct BridgeOptions {
    BridgeContinuity continuity = BridgeContinuity::G2;
    bool allowG1Fallback = true;          // Fall back to G1 biarc if G2 Newton fails
    units::Length positionTolerance{};    // Default 1 mm (coincident seam check)
    units::Angle headingTolerance{};      // Default 1e-5 rad
    units::Curvature lineThreshold{};     // Default 5e-4 rad/m (R >= 2000 m snaps to Line)
    std::size_t maxNewtonIterations = 40; // Iteration budget for the 3-clothoid G2 solve
};

// Output of bridgeBoundaryStates: ordered intrinsic ElementSpec records ready to splice
// between chain A and chain B inside an ElementChain (OpenDRIVE <planView> / "Elementfolge").
struct BridgeResult {
    BridgeStatus status = BridgeStatus::DegenerateInput;
    BridgeContinuity achievedContinuity = BridgeContinuity::G1;
    std::vector<ElementSpec> specs;             // Empty when endpoints already coincide
    units::Length totalLength{};                // Sum of emitted connector element lengths
    std::optional<units::Length> minRadius{};   // 1 / max(|kappa|), unset for pure Lines
};

BridgeOptions defaultBridgeOptions(
    BridgeContinuity continuity = BridgeContinuity::G2);

// Computes a connecting sequence of Line / Arc / Clothoid elements from `start`
// (exit of chain A) to `end` (entry of chain B):
//   1. Coincident seam -> empty specs
//   2. Collinear straight -> single Line
//   3. G1 -> closed-form symmetric biarc (Arc + Arc, degenerating to Line + Arc)
//   4. G2 -> 3-clothoid Hermite spline solved via damped Newton iteration
BridgeResult bridgeBoundaryStates(
    const BoundaryState& start,
    const BoundaryState& end,
    const BridgeOptions& options = defaultBridgeOptions());

} // namespace fit2d
