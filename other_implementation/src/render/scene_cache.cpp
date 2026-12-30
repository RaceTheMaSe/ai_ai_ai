#include <mp-units/math.h>

#include <algorithm>
#include <cmath>
#include <crosssection/profile.hpp>
#include <cstddef>
#include <curve2d/element.hpp>
#include <curve2d/project.hpp>
#include <render/scene_cache.hpp>
#include <units/quantity.hpp>
#include <unordered_set>
#include <utility>

namespace render
{
namespace
{

using mp_units::one;
using mp_units::angular::radian;
using mp_units::si::metre;

// Packed 0xRRGGBBAA color per horizontal element type (OpenDRIVE <geometry>;
// German RAL/RAA: "Lageplan-Elemente").
std::uint32_t elementColorRgba(
    const curve2d::Element&     el,
    const config::ColorSection& colors) noexcept
{
    const bool hasRate =
        mp_units::abs(el.curvatureRate) > 1e-9 * (radian / (metre * metre));
    if (hasRate)
    {
        return colors.clothoid();
    }
    const bool hasCurvature =
        mp_units::abs(el.startCurvature) > 1e-9 * (radian / metre);
    return hasCurvature ? colors.arc() : colors.line();
}

// Packed 0xRRGGBBAA fill color per lateral band type
// (OpenDRIVE <lane type="...">; German RAL/RASt: "Querschnittselement").
std::uint32_t laneBandColorRgba(crosssection::LaneKind kind) noexcept
{
    switch (kind)
    {
        case crosssection::LaneKind::Driving:  return 0x484d56c8u;
        case crosssection::LaneKind::Shoulder: return 0x62666cc0u;
        case crosssection::LaneKind::Curb:     return 0x9aa0a6d8u;
        case crosssection::LaneKind::Sidewalk: return 0x8a8278c0u;
        case crosssection::LaneKind::Median:   return 0x4b6e4bc0u;
    }
    return 0x484d56c8u;
}

RenderVertex makeLocalVertex(
    geom::Point2     worldPt,
    units::Elevation worldZ,
    geom::Point3     anchor,
    std::uint32_t    rgba) noexcept
{
    const double dx =
        ((worldPt.east - anchor.east) / (1.0 * metre)).numerical_value_in(one);
    const double dy =
        ((worldPt.north - anchor.north) / (1.0 * metre)).numerical_value_in(one);
    const double dz =
        ((worldZ - anchor.elevation) / (1.0 * metre)).numerical_value_in(one);
    return RenderVertex{
        static_cast<float>(dx),
        static_cast<float>(dy),
        static_cast<float>(dz),
        rgba};
}

RenderVertex makeLocalPoint3(
    geom::Point3  worldPt,
    geom::Point3  anchor,
    std::uint32_t rgba) noexcept
{
    return makeLocalVertex(
        geom::Point2{worldPt.east, worldPt.north},
        worldPt.elevation,
        anchor,
        rgba);
}

void appendDiamondDot(
    std::vector<RenderVertex>& out,
    geom::Point2               center,
    units::Elevation           worldZ,
    geom::Point3               anchor,
    float                      halfSizeM,
    std::uint32_t              rgba)
{
    const RenderVertex c = makeLocalVertex(center, worldZ, anchor, rgba);
    const RenderVertex n{c.x, c.y + halfSizeM, c.z, rgba};
    const RenderVertex s{c.x, c.y - halfSizeM, c.z, rgba};
    const RenderVertex e{c.x + halfSizeM, c.y, c.z, rgba};
    const RenderVertex w{c.x - halfSizeM, c.y, c.z, rgba};
    out.push_back(n);
    out.push_back(e);
    out.push_back(e);
    out.push_back(s);
    out.push_back(s);
    out.push_back(w);
    out.push_back(w);
    out.push_back(n);
}

std::optional<crosssection::SurfaceMaterial> resolveBandMaterial(
    const std::vector<crosssection::SurfacePatch>* patches,
    units::Station                                 station,
    bool                                           leftSide,
    std::size_t                                    bandIndex,
    units::Length                                  signedInnerT,
    units::Length                                  signedOuterT) noexcept
{
    if (patches == nullptr || patches->empty())
    {
        return std::nullopt;
    }
    const units::Length tLo = std::min(signedInnerT, signedOuterT);
    const units::Length tHi = std::max(signedInnerT, signedOuterT);

    std::optional<crosssection::SurfaceMaterial> hit;
    for (const crosssection::SurfacePatch& patch : *patches)
    {
        const units::Station sLo = std::min(patch.sStart, patch.sEnd);
        const units::Station sHi = std::max(patch.sStart, patch.sEnd);
        if (station < sLo || station > sHi)
        {
            continue;
        }
        if (patch.hasLateralFilter)
        {
            if (patch.byLaneIndex)
            {
                if (patch.leftSide != leftSide ||
                    bandIndex < patch.firstBand ||
                    bandIndex > patch.lastBand)
                {
                    continue;
                }
            }
            else
            {
                const units::Length pLo = std::min(patch.tMin, patch.tMax);
                const units::Length pHi = std::max(patch.tMin, patch.tMax);
                if (pHi <= tLo + 1e-4 * metre || pLo >= tHi - 1e-4 * metre)
                {
                    continue;
                }
            }
        }
        hit = patch.material;
    }
    return hit;
}

std::uint32_t surfaceMaterialColorRgba(crosssection::SurfaceMaterial mat) noexcept
{
    switch (mat)
    {
        case crosssection::SurfaceMaterial::Asphalt:     return 0x3a3e46d8u;
        case crosssection::SurfaceMaterial::Concrete:    return 0xb4b8bed8u;
        case crosssection::SurfaceMaterial::Cobblestone: return 0x8f7760d8u;
        case crosssection::SurfaceMaterial::Gravel:      return 0x9c927cd0u;
    }
    return 0x3a3e46d8u;
}

void appendStripQuads(
    std::vector<RenderVertex>&                     out,
    const std::vector<crosssection::LaneBand>&     bands,
    bool                                           leftSide,
    units::Station                                 midStation,
    const std::vector<crosssection::SurfacePatch>* patches,
    const crosssection::SideStripSample&           stripA,
    const crosssection::SideStripSample&           stripB,
    geom::Point3                                   anchor)
{
    const double  sideSign = leftSide ? 1.0 : -1.0;
    units::Length cumDist  = 0.0 * metre;
    for (std::size_t b = 0; b != bands.size(); ++b)
    {
        const units::Length nextDist = cumDist + bands[b].width;
        const units::Length t0       = sideSign * cumDist;
        const units::Length t1       = sideSign * nextDist;
        cumDist                      = nextDist;

        if (b + 1 >= stripA.edges.size() || b + 1 >= stripB.edges.size())
        {
            break;
        }
        const auto          mat  = resolveBandMaterial(patches, midStation, leftSide, b, t0, t1);
        const std::uint32_t rgba = mat ? surfaceMaterialColorRgba(*mat) : laneBandColorRgba(bands[b].kind);

        const RenderVertex a0    = makeLocalPoint3(stripA.edges[b], anchor, rgba);
        const RenderVertex a1    = makeLocalPoint3(stripA.edges[b + 1], anchor, rgba);
        const RenderVertex b0    = makeLocalPoint3(stripB.edges[b], anchor, rgba);
        const RenderVertex b1    = makeLocalPoint3(stripB.edges[b + 1], anchor, rgba);

        out.push_back(a0);
        out.push_back(a1);
        out.push_back(b1);
        out.push_back(a0);
        out.push_back(b1);
        out.push_back(b0);
    }
}

void tessellateCorridor(
    const doc::CorridorState&       state,
    geom::Point3                    anchor,
    float                           dotHalfM,
    const config::SettingsRegistry& settings,
    CorridorMesh&                   out)
{
    out.lineSegments.clear();
    out.ribbonTriangles.clear();
    const units::Elevation flatZ = anchor.elevation;

    // Emit PI (Point of Intersection; German: "Winkelpunkt") control legs and diamond dots
    // first so constraint errors stay visible in red instead of hiding placed vertices.
    if (state.vertices && !state.vertices->empty())
    {
        const auto&         verts    = *state.vertices;
        const std::uint32_t polyRgba = state.issues.empty() ? settings.colors.controlPolygon() : settings.colors.controlError();
        for (std::size_t i = 0; i + 1 < verts.size(); ++i)
        {
            out.lineSegments.push_back(
                makeLocalVertex(verts[i].position, flatZ, anchor, polyRgba));
            out.lineSegments.push_back(
                makeLocalVertex(verts[i + 1].position, flatZ, anchor, polyRgba));
        }
        for (const chain2d::Vertex& v : verts)
        {
            const std::uint32_t dotRgba = v.locked ? settings.colors.vertexLocked() : settings.colors.vertexFree();
            appendDiamondDot(
                out.lineSegments, v.position, flatZ, anchor, dotHalfM, dotRgba);
        }
    }

    if (!state.compiled || !state.issues.empty())
    {
        return;
    }

    auto refZAt = [&](units::Station st) -> units::Elevation {
        if (!state.verticalProfile)
        {
            return flatZ;
        }
        return vprofile::sampleElevation(*state.verticalProfile, st, flatZ).elevation;
    };

    const int    steps    = std::max(4, settings.comb.samplesPerElement());
    const bool   drawComb = settings.comb.enabled();
    const double combScaleM =
        (settings.comb.scale() / (1.0 * metre)).numerical_value_in(one);
    const double maxFrac = settings.comb.maxRadiusFraction();

    crosssection::SideStripSample leftA{}, rightA{}, leftB{}, rightB{};
    for (const curve2d::Element& el : state.compiled->elements)
    {
        const std::uint32_t rgba = elementColorRgba(el, settings.colors);
        for (int s = 0; s != steps; ++s)
        {
            const double           t0 = static_cast<double>(s) / steps;
            const double           t1 = static_cast<double>(s + 1) / steps;
            const curve2d::Sample  a  = el.evaluate(t0 * el.length);
            const curve2d::Sample  b  = el.evaluate(t1 * el.length);
            const units::Elevation zA = refZAt(a.station);
            const units::Elevation zB = refZAt(b.station);

            out.lineSegments.push_back(
                makeLocalVertex(a.frame.origin, zA, anchor, rgba));
            out.lineSegments.push_back(
                makeLocalVertex(b.frame.origin, zB, anchor, rgba));

            if (state.crossSection)
            {
                const units::Station midS = a.station + 0.5 * (b.station - a.station);
                crosssection::evaluateCrossSection(
                    *state.crossSection, a, zA, leftA, rightA);
                crosssection::evaluateCrossSection(
                    *state.crossSection, b, zB, leftB, rightB);
                appendStripQuads(
                    out.ribbonTriangles,
                    state.crossSection->leftBands,
                    /*leftSide=*/true,
                    midS,
                    state.materialPatches.get(),
                    leftA,
                    leftB,
                    anchor);
                appendStripQuads(
                    out.ribbonTriangles,
                    state.crossSection->rightBands,
                    /*leftSide=*/false,
                    midS,
                    state.materialPatches.get(),
                    rightA,
                    rightB,
                    anchor);
            }

            if (!drawComb) continue;
            const double k = (a.curvature / (radian / metre)).numerical_value_in(one);
            if (std::abs(k) <= 1e-9) continue;

            double offsetM = k * combScaleM;
            bool   clamped = false;
            if (maxFrac > 0.0)
            {
                const double limitM = maxFrac / std::abs(k);
                if (std::abs(offsetM) > limitM)
                {
                    offsetM = std::copysign(limitM, offsetM);
                    clamped = true;
                }
            }
            const geom::Point2 tip =
                a.frame.origin + (offsetM * metre) * a.frame.left;
            const std::uint32_t combRgba = clamped ? settings.colors.combClamped() : settings.colors.combNormal();
            out.lineSegments.push_back(
                makeLocalVertex(a.frame.origin, zA, anchor, combRgba));
            out.lineSegments.push_back(
                makeLocalVertex(tip, zA, anchor, combRgba));
        }
    }
}

void tessellateReferenceLayer(
    const app::ReferenceLayer&      layer,
    geom::Point3                    anchor,
    const config::SettingsRegistry& settings,
    CorridorMesh&                   out)
{
    out.lineSegments.clear();
    out.ribbonTriangles.clear();
    if (!layer.visible)
    {
        return;
    }

    const units::Elevation flatZ      = anchor.elevation;
    const std::uint32_t    rawRgba    = settings.colors.rawReference();
    const int              fitSamples = std::clamp(settings.comb.samplesPerElement(), 4, 32);

    for (const app::ImportedEdge& edge : layer.edges)
    {
        for (std::size_t i = 0; i + 1 < edge.localPoints.size(); ++i)
        {
            out.lineSegments.push_back(
                makeLocalVertex(edge.localPoints[i], flatZ, anchor, rawRgba));
            out.lineSegments.push_back(
                makeLocalVertex(edge.localPoints[i + 1], flatZ, anchor, rawRgba));
        }

        for (const curve2d::Element& el : edge.fit.elements)
        {
            const std::uint32_t rgba = elementColorRgba(el, settings.colors);
            for (int s = 0; s != fitSamples; ++s)
            {
                const double          t0 = static_cast<double>(s) / fitSamples;
                const double          t1 = static_cast<double>(s + 1) / fitSamples;
                const curve2d::Sample a  = el.evaluate(t0 * el.length);
                const curve2d::Sample b  = el.evaluate(t1 * el.length);
                out.lineSegments.push_back(
                    makeLocalVertex(a.frame.origin, flatZ, anchor, rgba));
                out.lineSegments.push_back(
                    makeLocalVertex(b.frame.origin, flatZ, anchor, rgba));
            }
        }
    }
}

} // namespace

std::vector<RenderVertex> buildGridLines(
    const CameraRig&                rig,
    double                          viewportHeightPx,
    geom::Point3                    anchor,
    const config::SettingsRegistry& settings)
{
    std::vector<RenderVertex> out;
    const auto&               cam = rig.camera();
    const double              mPerPx =
        (cam.worldTolerance(1.0, std::max(1.0, viewportHeightPx), cam.target) / (1.0 * metre))
            .numerical_value_in(one);
    if (mPerPx <= 1e-9)
    {
        return out;
    }

    const double minWorldStep = std::max(0.05, settings.viewport.minGridSpacingPx() * mPerPx);
    const double stepM        = std::pow(10.0, std::ceil(std::log10(minWorldStep)));
    const double majorStepM   = 5.0 * stepM;

    const double halfH =
        (cam.orthoHalfHeight / (1.0 * metre)).numerical_value_in(one) * 1.15;
    const double halfW = halfH * std::max(0.25, cam.aspectRatio);
    const double cx =
        ((cam.target.east - anchor.east) / (1.0 * metre)).numerical_value_in(one);
    const double cy =
        ((cam.target.north - anchor.north) / (1.0 * metre)).numerical_value_in(one);

    const auto e0 = static_cast<long long>(std::floor((cx - halfW) / stepM));
    const auto e1 = static_cast<long long>(std::ceil((cx + halfW) / stepM));
    const auto n0 = static_cast<long long>(std::floor((cy - halfH) / stepM));
    const auto n1 = static_cast<long long>(std::ceil((cy + halfH) / stepM));
    if ((e1 - e0) > 400 || (n1 - n0) > 400)
    {
        return out;
    }

    auto colorFor = [stepM, majorStepM, &settings](long long idx) noexcept -> std::uint32_t {
        if (idx == 0) return settings.colors.gridAxis();
        const double posM = static_cast<double>(idx) * stepM;
        if (std::abs(std::remainder(posM, majorStepM)) < 1e-6 * stepM)
        {
            return settings.colors.gridMajor();
        }
        return settings.colors.gridMinor();
    };

    const float minY = static_cast<float>(cy - halfH);
    const float maxY = static_cast<float>(cy + halfH);
    for (long long i = e0; i <= e1; ++i)
    {
        const float         x = static_cast<float>(static_cast<double>(i) * stepM);
        const std::uint32_t c = colorFor(i);
        out.push_back(RenderVertex{x, minY, 0.0f, c});
        out.push_back(RenderVertex{x, maxY, 0.0f, c});
    }

    const float minX = static_cast<float>(cx - halfW);
    const float maxX = static_cast<float>(cx + halfW);
    for (long long j = n0; j <= n1; ++j)
    {
        const float         y = static_cast<float>(static_cast<double>(j) * stepM);
        const std::uint32_t c = colorFor(j);
        out.push_back(RenderVertex{minX, y, 0.0f, c});
        out.push_back(RenderVertex{maxX, y, 0.0f, c});
    }
    return out;
}

std::optional<HoverFeedback> findClosestHover(
    const doc::Snapshot& snapshot,
    geom::Point2         cursorWorld,
    units::Length        vertexTol,
    units::Length        curveTol)
{
    std::optional<HoverFeedback> bestVertex;
    units::Length                bestVertexDist = vertexTol;

    for (const auto& state : snapshot.corridors)
    {
        if (!state || !state->vertices) continue;
        for (const chain2d::Vertex& v : *state->vertices)
        {
            const units::Length d = mp_units::hypot(
                v.position.east - cursorWorld.east,
                v.position.north - cursorWorld.north);
            if (d <= bestVertexDist)
            {
                bestVertexDist = d;
                bestVertex     = HoverFeedback{true, state->id, v.id, v.position};
            }
        }
    }
    if (bestVertex)
    {
        return bestVertex;
    }

    std::optional<HoverFeedback> bestCurve;
    units::Length                bestCurveDist = curveTol;
    for (const auto& state : snapshot.corridors)
    {
        if (!state || !state->compiled || state->compiled->elements.empty()) continue;
        const auto hit = curve2d::pickNearest(
            state->compiled->elements,
            state->compiled->bounds,
            cursorWorld,
            bestCurveDist);
        if (hit && hit->distance <= bestCurveDist)
        {
            bestCurveDist = hit->distance;
            bestCurve     = HoverFeedback{false, state->id, 0, hit->sample.frame.origin};
        }
    }
    return bestCurve;
}

std::vector<RenderVertex> buildHoverLines(
    const std::optional<HoverFeedback>& hover,
    geom::Point3                        anchor,
    double                              metresPerPixel,
    const config::SettingsRegistry&     settings)
{
    std::vector<RenderVertex> out;
    if (!hover)
    {
        return out;
    }
    const double basePx = hover->isVertex ? (settings.viewport.dotRadiusPx() * 1.65) : (settings.viewport.dotRadiusPx() * 1.25);
    const float  halfM  = std::clamp(
        static_cast<float>(basePx * std::max(1e-4, metresPerPixel)),
        0.2f,
        60.0f);
    appendDiamondDot(
        out,
        hover->point,
        anchor.elevation,
        anchor,
        halfM,
        settings.colors.hoverHighlight());
    return out;
}

void SceneCache::setAnchor(geom::Point3 anchor) noexcept
{
    anchor_         = anchor;
    syncedRevision_ = 0;
    refSignature_.clear();
}

bool SceneCache::sync(
    const doc::Snapshot&            snapshot,
    const config::SettingsRegistry& settings,
    double                          metresPerPixel)
{
    const double safeMpp = std::max(1e-4, metresPerPixel);
    const bool   zoomChanged =
        (lastMetresPerPixel_ <= 0.0) ||
        (std::abs(safeMpp - lastMetresPerPixel_) > 0.10 * lastMetresPerPixel_);
    if (!zoomChanged && snapshot.revision == syncedRevision_ && syncedRevision_ != 0)
    {
        return false;
    }

    const float dotHalfM = std::clamp(
        static_cast<float>(settings.viewport.dotRadiusPx() * safeMpp),
        0.15f,
        50.0f);
    std::unordered_set<doc::CorridorId> dirtyIds;
    for (const doc::DirtySpan& span : snapshot.dirtySpans)
    {
        dirtyIds.insert(span.corridorId);
    }

    std::unordered_set<doc::CorridorId> liveIds;
    liveIds.reserve(snapshot.corridors.size());
    bool changed = false;

    for (const auto& state : snapshot.corridors)
    {
        if (!state) continue;
        liveIds.insert(state->id);

        const auto existing = corridors_.find(state->id);
        const bool isNew    = (existing == corridors_.end());
        const bool markedDirty =
            zoomChanged ||
            (syncedRevision_ == 0) ||
            dirtyIds.contains(state->id) ||
            (state->contentRevision > syncedRevision_);

        if (!isNew && !markedDirty)
        {
            continue;
        }

        CorridorMesh& mesh = corridors_[state->id];
        tessellateCorridor(*state, anchor_, dotHalfM, settings, mesh);
        mesh.uploadVersion = nextVersion_++;
        changed            = true;
    }

    for (auto it = corridors_.begin(); it != corridors_.end();)
    {
        if (!liveIds.contains(it->first))
        {
            it      = corridors_.erase(it);
            changed = true;
        }
        else
        {
            ++it;
        }
    }

    syncedRevision_     = snapshot.revision;
    lastMetresPerPixel_ = safeMpp;
    return changed;
}

bool SceneCache::syncReferenceLayers(
    std::span<const app::ReferenceLayer> layers,
    const config::SettingsRegistry&      settings)
{
    std::vector<LayerSig> sig;
    sig.reserve(layers.size());
    for (const app::ReferenceLayer& layer : layers)
    {
        sig.emplace_back(layer.id, layer.visible, layer.edges.size(), layer.preset);
    }
    if (sig == refSignature_)
    {
        return false;
    }

    std::unordered_set<app::LayerId> liveIds;
    liveIds.reserve(layers.size());
    for (const app::ReferenceLayer& layer : layers)
    {
        liveIds.insert(layer.id);
        CorridorMesh& mesh = refLayers_[layer.id];
        tessellateReferenceLayer(layer, anchor_, settings, mesh);
        mesh.uploadVersion = nextVersion_++;
    }

    for (auto it = refLayers_.begin(); it != refLayers_.end();)
    {
        if (!liveIds.contains(it->first))
        {
            it = refLayers_.erase(it);
        }
        else
        {
            ++it;
        }
    }

    refSignature_ = std::move(sig);
    return true;
}

} // namespace render
