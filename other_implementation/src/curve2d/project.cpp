#include <curve2d/project.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <mp-units/math.h>

namespace curve2d {
namespace {

using mp_units::one;
using mp_units::angular::radian;
using mp_units::si::metre;

units::Length dot(geom::Vector2<units::Length> v, geom::Direction2 d) {
    return v.x * d.x() + v.y * d.y();
}

Hit buildHit(
    const Element& el,
    std::size_t index,
    geom::Point2 query,
    units::Length u,
    bool interior)
{
    const units::Length clamped = std::clamp(u, 0.0 * metre, el.length);
    const Sample smp = el.evaluate(clamped);
    const geom::Vector2<units::Length> delta = query - smp.frame.origin;
    const units::Length lateral = dot(delta, smp.frame.left);
    const units::Length dist = mp_units::hypot(delta.x, delta.y);
    return Hit{index, smp.station, lateral, dist, interior, smp};
}

Hit projectSingle(
    const Element& el,
    std::size_t index,
    geom::Point2 query,
    std::optional<units::Length> seed)
{
    if (el.length <= 1e-9 * metre) {
        return buildHit(el, index, query, 0.0 * metre, false);
    }

    units::Length u = 0.0 * metre;
    if (seed && *seed >= 0.0 * metre && *seed <= el.length) {
        u = *seed;
    } else {
        const units::Angle sweep =
            mp_units::abs(el.startCurvature * el.length) +
            0.5 * mp_units::abs(el.curvatureRate * el.length * el.length);
        const int samples = std::clamp(
            static_cast<int>(std::ceil((sweep / (0.2 * radian)).numerical_value_in(one))) + 2,
            4, 32);

        units::Length bestDist = std::numeric_limits<double>::infinity() * metre;
        for (int i = 0; i <= samples; ++i) {
            const units::Length cand =
                (static_cast<double>(i) / static_cast<double>(samples)) * el.length;
            const geom::Vector2<units::Length> delta = query - el.evaluate(cand).frame.origin;
            const units::Length d = mp_units::hypot(delta.x, delta.y);
            if (d < bestDist) {
                bestDist = d;
                u = cand;
            }
        }
    }

    units::Length lo = 0.0 * metre;
    units::Length hi = el.length;

    for (int iter = 0; iter < 12; ++iter) {
        const Sample smp = el.evaluate(u);
        const geom::Vector2<units::Length> delta = query - smp.frame.origin;
        const units::Length residual = dot(delta, smp.frame.tangent);
        if (mp_units::abs(residual) < 1e-9 * metre) {
            const bool inside = (u > 1e-9 * metre && u < el.length - 1e-9 * metre);
            return buildHit(el, index, query, u, inside);
        }

        if (residual > 0.0 * metre) lo = u;
        else                        hi = u;

        const units::Length lateral = dot(delta, smp.frame.left);
        const double kt = ((smp.curvature * lateral) / radian).numerical_value_in(one);
        const double denom = std::max(0.05, 1.0 - kt);

        units::Length next = u + residual / denom;
        if (next <= lo || next >= hi) {
            next = 0.5 * (lo + hi);
        }
        if (mp_units::abs(next - u) < 1e-9 * metre) {
            u = next;
            break;
        }
        u = next;
    }

    const bool inside = (u > 1e-7 * metre && u < el.length - 1e-7 * metre);
    Hit best = buildHit(el, index, query, u, inside);
    const Hit atStart = buildHit(el, index, query, 0.0 * metre, false);
    const Hit atEnd   = buildHit(el, index, query, el.length, false);

    if (atStart.distance + 1e-12 * metre < best.distance) best = atStart;
    if (atEnd.distance   + 1e-12 * metre < best.distance) best = atEnd;
    return best;
}

} // namespace

Hit projectTracked(
    std::span<const Element> elements,
    geom::Point2 query,
    Hint& hint,
    units::Length fallbackRadius)
{
    const std::size_t n = elements.size();
    const std::size_t clampedIdx = std::min(hint.index, n - 1);
    const std::size_t first = (clampedIdx > 0) ? clampedIdx - 1 : 0;
    const std::size_t last  = std::min(n - 1, clampedIdx + 1);

    Hit best{};
    best.distance = std::numeric_limits<double>::infinity() * metre;

    for (std::size_t i = first; i <= last; ++i) {
        const std::optional<units::Length> seed =
            (i == clampedIdx) ? std::optional{hint.local} : std::nullopt;
        const Hit cand = projectSingle(elements[i], i, query, seed);
        if (cand.distance < best.distance) best = cand;
    }

    if (best.distance > fallbackRadius) {
        for (std::size_t i = 0; i < n; ++i) {
            const Hit cand = projectSingle(elements[i], i, query, std::nullopt);
            if (cand.distance < best.distance) best = cand;
        }
    }

    hint.index = best.index;
    hint.local = best.station - elements[best.index].start;
    return best;
}

std::optional<Hit> pickNearest(
    std::span<const Element> elements,
    std::span<const Bounds> bounds,
    geom::Point2 query,
    units::Length maxDistance)
{
    units::Length bestDist = maxDistance;
    std::optional<Hit> best;

    for (std::size_t i = 0; i < elements.size(); ++i) {
        if (bounds[i].lowerBoundDistance(query) > bestDist) continue;
        const Hit cand = projectSingle(elements[i], i, query, std::nullopt);
        if (cand.distance <= bestDist) {
            bestDist = cand.distance;
            best = cand;
        }
    }
    return best;
}

} // namespace curve2d
