#pragma once
#include <algorithm>
#include <cstddef>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <mp-units/math.h>

#include <chain2d/chain.hpp>
#include <curve2d/project.hpp>
#include <doc/snapshot.hpp>
#include <geom/point.hpp>
#include <units/quantity.hpp>

namespace editor {

struct HandleHit {
    doc::CorridorId corridorId = 0;
    chain2d::VertexId vertexId = 0;
    units::Length distance{};
};

struct CurveHit {
    std::shared_ptr<const doc::CorridorState> state;
    curve2d::Hit hit{};
    std::optional<chain2d::VertexId> owner{};
};

inline units::Length pointDistance(geom::Point2 a, geom::Point2 b) {
    const geom::Vector2<units::Length> d = a - b;
    return mp_units::hypot(d.x, d.y);
}

inline std::optional<HandleHit> pickHandle(
    const doc::Snapshot& snap,
    geom::Point2 cursor,
    units::Length maxDistance)
{
    units::Length bestDist = maxDistance;
    std::optional<HandleHit> best;

    for (const std::shared_ptr<const doc::CorridorState>& state : snap.corridors) {
        if (!state || !state->vertices) continue;
        for (const chain2d::Vertex& v : *state->vertices) {
            const units::Length d = pointDistance(cursor, v.position);
            if (d <= bestDist) {
                bestDist = d;
                best = HandleHit{state->id, v.id, d};
            }
        }
    }
    return best;
}

inline std::optional<CurveHit> pickCurve(
    const doc::Snapshot& snap,
    geom::Point2 cursor,
    units::Length maxDistance)
{
    units::Length bestDist = maxDistance;
    std::optional<CurveHit> best;

    for (const std::shared_ptr<const doc::CorridorState>& state : snap.corridors) {
        if (!state || !state->compiled || state->compiled->elements.empty()) continue;
        const std::optional<curve2d::Hit> hit = curve2d::pickNearest(
            state->compiled->elements,
            state->compiled->bounds,
            cursor,
            bestDist);
        if (!hit) continue;

        bestDist = hit->distance;
        std::optional<chain2d::VertexId> owner{};
        if (hit->index < state->compiled->origins.size() &&
            state->compiled->origins[hit->index] != 0) {
            owner = state->compiled->origins[hit->index];
        }
        best = CurveHit{state, *hit, owner};
    }
    return best;
}

inline std::size_t findInsertSlot(
    std::span<const chain2d::Vertex> vertices,
    const CurveHit& curveHit)
{
    using mp_units::si::metre;

    if (curveHit.owner) {
        for (std::size_t i = 1; i + 1 < vertices.size(); ++i) {
            if (vertices[i].id == *curveHit.owner) return i;
        }
    }

    const geom::Point2 target = curveHit.hit.sample.frame.origin;
    std::size_t bestSlot = 1;
    units::Length bestDist = std::numeric_limits<double>::infinity() * metre;

    for (std::size_t i = 1; i < vertices.size(); ++i) {
        const geom::Point2 a = vertices[i - 1].position;
        const geom::Vector2<units::Length> ab = vertices[i].position - a;
        const auto lenSq = ab.x * ab.x + ab.y * ab.y;

        double t = 0.0;
        if (lenSq > 1e-12 * metre * metre) {
            const geom::Vector2<units::Length> ap = target - a;
            t = std::clamp(
                ((ap.x * ab.x + ap.y * ab.y) / lenSq).numerical_value_in(mp_units::one),
                0.0, 1.0);
        }

        const units::Length d = pointDistance(target, a + t * ab);
        if (d < bestDist) {
            bestDist = d;
            bestSlot = i;
        }
    }
    return bestSlot;
}

} // namespace editor
