#include <render/handles.hpp>

#include <algorithm>
#include <cmath>

#include <curve2d/element.hpp>
#include <mp-units/math.h>
#include <vprofile/profile.hpp>

namespace render {
namespace {

using mp_units::one;
using mp_units::si::metre;

double toM(units::Length v) noexcept {
    return (v / (1.0 * metre)).numerical_value_in(one);
}

double eastM(units::East e) noexcept {
    return (e.quantity_from(units::origin::east) / (1.0 * metre)).numerical_value_in(one);
}

double northM(units::North n) noexcept {
    return (n.quantity_from(units::origin::north) / (1.0 * metre)).numerical_value_in(one);
}

double elevM(units::Elevation z) noexcept {
    return (z.quantity_from(units::origin::elevation) / (1.0 * metre)).numerical_value_in(one);
}

units::Length totalBandWidth(const std::vector<crosssection::LaneBand>& bands) noexcept {
    units::Length sum = 0.0 * metre;
    for (const crosssection::LaneBand& b : bands) {
        sum = sum + b.width;
    }
    return sum;
}
std::optional<curve2d::Sample> sampleCorridorAtStation(
    const doc::CorridorState& state,
    units::Station targetStation)
{
    if (!state.compiled || state.compiled->elements.empty()) {
        return std::nullopt;
    }
    const auto& elems = state.compiled->elements;
    for (const curve2d::Element& el : elems) {
        const units::Station endS = el.start + el.length;
        if (targetStation <= endS) {
            const units::Length local =
                std::clamp(targetStation - el.start, 0.0 * metre, el.length);
            return el.evaluate(local);
        }
    }
    const curve2d::Element& last = elems.back();
    return last.evaluate(last.length);
}

units::Elevation refElevationAt(
    const doc::CorridorState& state,
    units::Station station,
    units::Elevation fallbackZ)
{
    if (!state.verticalProfile) {
        return fallbackZ;
    }
    return vprofile::sampleElevation(*state.verticalProfile, station, fallbackZ).elevation;
}

void appendGizmoDiamond(
    std::vector<RenderVertex>& out,
    geom::Point3 worldPos,
    geom::Point3 anchor,
    float halfM,
    std::uint32_t rgba)
{
    const float cx = static_cast<float>(
        ((worldPos.east - anchor.east) / (1.0 * metre)).numerical_value_in(one));
    const float cy = static_cast<float>(
        ((worldPos.north - anchor.north) / (1.0 * metre)).numerical_value_in(one));
    const float cz = static_cast<float>(
        ((worldPos.elevation - anchor.elevation) / (1.0 * metre)).numerical_value_in(one));

    const RenderVertex n{cx, cy + halfM, cz, rgba};
    const RenderVertex s{cx, cy - halfM, cz, rgba};
    const RenderVertex e{cx + halfM, cy, cz, rgba};
    const RenderVertex w{cx - halfM, cy, cz, rgba};
    const RenderVertex u{cx, cy, cz + halfM, rgba};
    const RenderVertex d{cx, cy, cz - halfM, rgba};
    out.push_back(n); out.push_back(e);
    out.push_back(e); out.push_back(s);
    out.push_back(s); out.push_back(w);
    out.push_back(w); out.push_back(n);
    out.push_back(u); out.push_back(d);
}

} // namespace
std::optional<OffsetRange> resolveLateralSpan(
    const crosssection::CrossSectionSpec& spec,
    const LateralSelection& selection) noexcept
{
    if (const auto* raw = std::get_if<OffsetRange>(&selection)) {
        const units::Length lo = std::min(raw->tMin, raw->tMax);
        const units::Length hi = std::max(raw->tMin, raw->tMax);
        return OffsetRange{lo, hi};
    }

    const auto& lane = std::get<LaneRange>(selection);
    const auto& bands =
        (lane.side == CrossSectionSide::Left) ? spec.leftBands : spec.rightBands;
    if (lane.firstBand >= bands.size() || lane.lastBand < lane.firstBand) {
        return std::nullopt;
    }

    const std::size_t last = std::min(lane.lastBand, bands.size() - 1);
    units::Length inner = 0.0 * metre;
    for (std::size_t i = 0; i != lane.firstBand; ++i) {
        inner = inner + bands[i].width;
    }
    units::Length outer = inner;
    for (std::size_t i = lane.firstBand; i <= last; ++i) {
        outer = outer + bands[i].width;
    }

    if (lane.side == CrossSectionSide::Left) {
        return OffsetRange{inner, outer};
    }
    return OffsetRange{-outer, -inner};
}
std::vector<HandleDescriptor> buildHandles(
    const doc::Snapshot& snapshot,
    EditDomain domain,
    geom::Point3 anchor,
    const std::optional<SurfaceRegion>& activeRegion)
{
    std::vector<HandleDescriptor> out;
    if (domain == EditDomain::Horizontal) {
        return out;
    }

    const units::Elevation flatZ = anchor.elevation;
    for (const auto& state : snapshot.corridors) {
        if (!state || !state->compiled || state->compiled->elements.empty()) {
            continue;
        }

        if (domain == EditDomain::Longitudinal && state->verticalProfile) {
            const auto& verts = state->verticalProfile->vertices;
            for (std::size_t i = 0; i != verts.size(); ++i) {
                const auto smp = sampleCorridorAtStation(*state, verts[i].station);
                if (!smp) continue;
                out.push_back(HandleDescriptor{
                    HandleKind::VerticalPvi,
                    state->id,
                    i,
                    geom::Point3{
                        smp->frame.origin.east,
                        smp->frame.origin.north,
                        verts[i].elevation
                    },
                    verts[i].station,
                    0.0 * metre,
                    0x50d8ffffu
                });
            }
        } else if (domain == EditDomain::CrossSection && state->crossSection) {
            const auto& xsec = *state->crossSection;
            const units::Length leftW = totalBandWidth(xsec.leftBands);
            const units::Length rightW = totalBandWidth(xsec.rightBands);
            for (std::size_t i = 0; i != xsec.slopeKeys.size(); ++i) {
                const auto& key = xsec.slopeKeys[i];
                const auto smp = sampleCorridorAtStation(*state, key.station);
                if (!smp) continue;
                const units::Elevation refZ = refElevationAt(*state, key.station, flatZ);
                out.push_back(HandleDescriptor{
                    HandleKind::SlopeCenter,
                    state->id,
                    i,
                    geom::Point3{smp->frame.origin.east, smp->frame.origin.north, refZ},
                    key.station,
                    0.0 * metre,
                    0xffd24cffu
                });
                if (leftW > 0.0 * metre) {
                    const geom::Point2 xy = smp->frame.origin + leftW * smp->frame.left;
                    out.push_back(HandleDescriptor{
                        HandleKind::SlopeLeftWing,
                        state->id,
                        i,
                        geom::Point3{xy.east, xy.north, refZ + leftW * key.leftSlope},
                        key.station,
                        leftW,
                        0x64dc78ffu
                    });
                }
                if (rightW > 0.0 * metre) {
                    const geom::Point2 xy = smp->frame.origin + (-rightW) * smp->frame.left;
                    out.push_back(HandleDescriptor{
                        HandleKind::SlopeRightWing,
                        state->id,
                        i,
                        geom::Point3{xy.east, xy.north, refZ + rightW * key.rightSlope},
                        key.station,
                        rightW,
                        0xff9b32ffu
                    });
                }
            }
        } else if (domain == EditDomain::Span &&
                   activeRegion &&
                   activeRegion->corridorId == state->id)
        {
            if (const auto s0 = sampleCorridorAtStation(*state, activeRegion->sStart)) {
                out.push_back(HandleDescriptor{
                    HandleKind::SpanStart,
                    state->id,
                    0,
                    geom::Point3{
                        s0->frame.origin.east,
                        s0->frame.origin.north,
                        refElevationAt(*state, activeRegion->sStart, flatZ)
                    },
                    activeRegion->sStart,
                    0.0 * metre,
                    0x64e6ffffu
                });
            }
            if (const auto s1 = sampleCorridorAtStation(*state, activeRegion->sEnd)) {
                out.push_back(HandleDescriptor{
                    HandleKind::SpanEnd,
                    state->id,
                    1,
                    geom::Point3{
                        s1->frame.origin.east,
                        s1->frame.origin.north,
                        refElevationAt(*state, activeRegion->sEnd, flatZ)
                    },
                    activeRegion->sEnd,
                    0.0 * metre,
                    0xff64e6ffu
                });
            }
        }
    }
    return out;
}
std::optional<HandleDescriptor> pickHandle(
    const std::vector<HandleDescriptor>& handles,
    const viewport::Camera& camera,
    ViewportSize viewportSize,
    double cursorXPx,
    double cursorYPx,
    double tolerancePx)
{
    std::optional<HandleDescriptor> best;
    double bestDist = tolerancePx;

    for (const HandleDescriptor& h : handles) {
        const auto ndc = camera.project(h.worldPos);
        if (!ndc) continue;
        const double sx = (ndc->x + 1.0) * 0.5 * viewportSize.widthPx;
        const double sy = (1.0 - ndc->y) * 0.5 * viewportSize.heightPx;
        const double dist = std::hypot(sx - cursorXPx, sy - cursorYPx);
        if (dist <= bestDist) {
            bestDist = dist;
            best = h;
        }
    }
    return best;
}

std::optional<units::Elevation> intersectVerticalAxis(
    const viewport::Ray3& ray,
    geom::Point2 axisXY) noexcept
{
    // Closest point on vertical line P(z) = (ax, ay, z) to ray O + t * D.
    const double dx = ray.direction.x();
    const double dy = ray.direction.y();
    const double denom = dx * dx + dy * dy;
    if (denom <= 1e-8) {
        return std::nullopt;
    }

    const double rx = eastM(axisXY.east) - eastM(ray.origin.east);
    const double ry = northM(axisXY.north) - northM(ray.origin.north);
    const double t = (rx * dx + ry * dy) / denom;
    if (t < 0.0 || !std::isfinite(t)) {
        return std::nullopt;
    }

    const double z = elevM(ray.origin.elevation) + t * ray.direction.z();
    return units::origin::elevation + z * metre;
}

std::vector<RenderVertex> buildHandleLines(
    const std::vector<HandleDescriptor>& handles,
    geom::Point3 anchor,
    double metresPerPixel,
    const config::SettingsRegistry& settings)
{
    std::vector<RenderVertex> out;
    out.reserve(handles.size() * 10);
    const float halfM = std::clamp(
        static_cast<float>(settings.viewport.dotRadiusPx() * 1.45 * std::max(1e-4, metresPerPixel)),
        0.2f,
        60.0f);
    for (const HandleDescriptor& h : handles) {
        appendGizmoDiamond(out, h.worldPos, anchor, halfM, h.rgba);
    }
    return out;
}

namespace {

void emitClippedSideQuads(
    std::vector<RenderVertex>& out,
    const std::vector<crosssection::LaneBand>& bands,
    double sideSign,
    const curve2d::Sample& smpA,
    const curve2d::Sample& smpB,
    units::Elevation refZA,
    units::Elevation refZB,
    units::CrossSlope slopeA,
    units::CrossSlope slopeB,
    const std::optional<OffsetRange>& filter,
    geom::Point3 anchor,
    std::uint32_t rgba)
{
    units::Length innerDist = 0.0 * metre;
    for (const crosssection::LaneBand& band : bands) {
        const units::Length outerDist = innerDist + band.width;
        const units::Length s0 = (sideSign > 0.0) ? innerDist : -outerDist;
        const units::Length s1 = (sideSign > 0.0) ? outerDist : -innerDist;
        innerDist = outerDist;

        const units::Length clipLo = filter ? std::max(s0, filter->tMin) : s0;
        const units::Length clipHi = filter ? std::min(s1, filter->tMax) : s1;
        if (clipHi <= clipLo + 1e-4 * metre) {
            continue;
        }

        auto makeCorner = [&](
            const curve2d::Sample& smp,
            units::Elevation refZ,
            units::CrossSlope slope,
            units::Length signedT)
        {
            const geom::Point2 xy = smp.frame.origin + signedT * smp.frame.left;
            const units::Length absT = mp_units::abs(signedT);
            const units::Elevation z = refZ + absT * slope + 0.03 * metre;
            return RenderVertex{
                static_cast<float>(((xy.east - anchor.east) / (1.0 * metre)).numerical_value_in(one)),
                static_cast<float>(((xy.north - anchor.north) / (1.0 * metre)).numerical_value_in(one)),
                static_cast<float>(((z - anchor.elevation) / (1.0 * metre)).numerical_value_in(one)),
                rgba
            };
        };

        const RenderVertex a0 = makeCorner(smpA, refZA, slopeA, clipLo);
        const RenderVertex a1 = makeCorner(smpA, refZA, slopeA, clipHi);
        const RenderVertex b0 = makeCorner(smpB, refZB, slopeB, clipLo);
        const RenderVertex b1 = makeCorner(smpB, refZB, slopeB, clipHi);
        out.push_back(a0); out.push_back(a1); out.push_back(b1);
        out.push_back(a0); out.push_back(b1); out.push_back(b0);
    }
}

} // namespace
std::vector<RenderVertex> buildRegionHighlight(
    const doc::Snapshot& snapshot,
    const std::optional<SurfaceRegion>& region,
    geom::Point3 anchor,
    const config::SettingsRegistry& settings)
{
    std::vector<RenderVertex> out;
    if (!region) {
        return out;
    }
    const auto state = snapshot.find(region->corridorId);
    if (!state || !state->compiled || !state->crossSection) {
        return out;
    }

    const units::Station sLo = std::min(region->sStart, region->sEnd);
    const units::Station sHi = std::max(region->sStart, region->sEnd);
    if (sHi <= sLo + 1e-3 * metre) {
        return out;
    }

    std::optional<OffsetRange> lateralFilter;
    if (region->lateral) {
        lateralFilter = resolveLateralSpan(*state->crossSection, *region->lateral);
        if (!lateralFilter) {
            return out;
        }
    }

    const std::uint32_t rgba = (settings.colors.hoverHighlight() & 0xffffff00u) | 0x66u;
    const units::Elevation flatZ = anchor.elevation;
    const int steps = std::max(8, settings.comb.samplesPerElement());

    for (const curve2d::Element& el : state->compiled->elements) {
        const units::Station elStart = std::max(el.start, sLo);
        const units::Station elEnd = std::min(el.start + el.length, sHi);
        if (elEnd <= elStart + 1e-4 * metre) {
            continue;
        }
        const units::Length span = elEnd - elStart;
        for (int s = 0; s != steps; ++s) {
            const units::Station stA = elStart + (static_cast<double>(s) / steps) * span;
            const units::Station stB = elStart + (static_cast<double>(s + 1) / steps) * span;
            const curve2d::Sample smpA = el.evaluate(stA - el.start);
            const curve2d::Sample smpB = el.evaluate(stB - el.start);
            const units::Elevation zA = refElevationAt(*state, stA, flatZ);
            const units::Elevation zB = refElevationAt(*state, stB, flatZ);
            const auto qA = crosssection::sampleCrossSlope(*state->crossSection, stA);
            const auto qB = crosssection::sampleCrossSlope(*state->crossSection, stB);

            emitClippedSideQuads(
                out, state->crossSection->leftBands, +1.0,
                smpA, smpB, zA, zB, qA.left, qB.left, lateralFilter, anchor, rgba);
            emitClippedSideQuads(
                out, state->crossSection->rightBands, -1.0,
                smpA, smpB, zA, zB, qA.right, qB.right, lateralFilter, anchor, rgba);
        }
    }
    return out;
}

} // namespace render
