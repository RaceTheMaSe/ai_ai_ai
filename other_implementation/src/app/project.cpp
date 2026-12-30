#include <mp-units/math.h>

#include <algorithm>
#include <app/project.hpp>
#include <cmath>
#include <doc/source_commands.hpp>
#include <memory>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace app
{
namespace
{

using mp_units::angular::radian;
using mp_units::si::metre;

// Padding around each imported edge's 2D axis-aligned bounding box
// (German: "Hüllrechteck") so curved arc/clothoid bulges and pick queries
// near edge boundaries are never culled prematurely.
constexpr units::Length kEdgeBoundsMargin = 20.0 * metre;

// Minimum split distance away from either end of an element (1 mm).
constexpr units::Length kMinSplitLength = 1e-3 * metre;

// Thresholds used when classifying evaluated curve2d::Element records back
// into intrinsic fit2d::ElementSpec entries and coalescing compatible joins.
constexpr units::CurvatureRate kRateZeroTol      = 1e-12 * (radian / (metre * metre));
constexpr units::Curvature     kCurvatureZeroTol = 1e-9 * (radian / metre);

curve2d::Bounds computeEdgeBounds(const std::vector<geom::Point2>& pts) noexcept
{
    units::East  minE = pts.front().east;
    units::East  maxE = minE;
    units::North minN = pts.front().north;
    units::North maxN = minN;
    for (const geom::Point2& pt : pts)
    {
        minE = std::min(minE, pt.east);
        maxE = std::max(maxE, pt.east);
        minN = std::min(minN, pt.north);
        maxN = std::max(maxN, pt.north);
    }
    return curve2d::Bounds{
        geom::Point2{minE - kEdgeBoundsMargin, minN - kEdgeBoundsMargin},
        geom::Point2{maxE + kEdgeBoundsMargin, maxN + kEdgeBoundsMargin}};
}

fit2d::ElementSpec specFromElement(const curve2d::Element& el) noexcept
{
    const units::Curvature endCurvature =
        el.startCurvature + el.curvatureRate * el.length;

    fit2d::SegmentKind kind = fit2d::SegmentKind::Line;
    if (mp_units::abs(el.curvatureRate) > kRateZeroTol)
    {
        kind = fit2d::SegmentKind::Clothoid;
    }
    else if (mp_units::abs(el.startCurvature) > kCurvatureZeroTol)
    {
        kind = fit2d::SegmentKind::Arc;
    }

    return fit2d::ElementSpec{
        kind,
        el.length,
        el.startCurvature,
        endCurvature};
}

// Appends `next` onto `out`, fusing adjacent compatible elements (e.g. after splitting
// and re-merging an ElementChain) so split -> merge reproduces the original segment list.
void appendCoalescedSpec(
    std::vector<fit2d::ElementSpec>& out,
    const fit2d::ElementSpec&        next)
{
    if (next.length <= kMinSplitLength)
    {
        return;
    }
    if (out.empty())
    {
        out.push_back(next);
        return;
    }

    fit2d::ElementSpec& prev = out.back();
    if (prev.kind == fit2d::SegmentKind::Line &&
        next.kind == fit2d::SegmentKind::Line)
    {
        prev.length = prev.length + next.length;
        return;
    }

    if (prev.kind == fit2d::SegmentKind::Arc &&
        next.kind == fit2d::SegmentKind::Arc &&
        mp_units::abs(prev.endCurvature - next.startCurvature) <= kCurvatureZeroTol)
    {
        prev.length       = prev.length + next.length;
        prev.endCurvature = next.endCurvature;
        return;
    }

    if (prev.kind == fit2d::SegmentKind::Clothoid &&
        next.kind == fit2d::SegmentKind::Clothoid &&
        mp_units::abs(prev.endCurvature - next.startCurvature) <= kCurvatureZeroTol)
    {
        const units::CurvatureRate ratePrev =
            (prev.endCurvature - prev.startCurvature) / prev.length;
        const units::CurvatureRate rateNext =
            (next.endCurvature - next.startCurvature) / next.length;
        if (mp_units::abs(ratePrev - rateNext) <= 1e-9 * (radian / (metre * metre)))
        {
            prev.length       = prev.length + next.length;
            prev.endCurvature = next.endCurvature;
            return;
        }
    }

    out.push_back(next);
}

} // namespace

Project::Project() : store_(document_.buildSnapshot()),
                     session_(document_, store_, history_) {}

void Project::setLocalAnchor(const geo::GeographicCoords& anchor)
{
    const auto previousFrame = localFrame_;
    const auto nextFrame     = geo::SpatialReference::createLocalTangentPlane(anchor);
    localFrame_              = nextFrame;

    if (!previousFrame || previousFrame->isEquivalentTo(*nextFrame))
    {
        return;
    }

    for (ReferenceLayer& layer : layers_)
    {
        const fit2d::PipelineSettings cfg = fit2d::presetSettings(layer.preset);
        for (ImportedEdge& edge : layer.edges)
        {
            std::vector<geom::Point2> moved;
            moved.reserve(edge.localPoints.size());
            for (const geom::Point2& pt : edge.localPoints)
            {
                const geo::GeoPoint oldPt(
                    previousFrame,
                    geo::MetricCoords{
                        pt.east,
                        pt.north,
                        units::origin::elevation + 0.0 * metre});
                if (const auto nextPt = oldPt.transform(nextFrame).toLocalPoint2())
                {
                    moved.push_back(*nextPt);
                }
            }
            if (moved.size() >= 2)
            {
                edge.localPoints = std::move(moved);
                edge.localBounds = computeEdgeBounds(edge.localPoints);
                edge.fit         = fit2d::fitPolyline(edge.localPoints, cfg);
            }
        }
    }
}

LayerId Project::importOsmLayer(
    const std::filesystem::path& filePath,
    fit2d::SourcePreset          preset)
{
    const auto rawWays    = io::osm::loadHighwayWays(filePath);
    const auto splitEdges = io::osm::splitAtSharedNodes(rawWays);

    ReferenceLayer layer{};
    layer.id      = nextLayerId_++;
    layer.name    = filePath.filename().string();
    layer.visible = true;
    layer.preset  = preset;

    if (!splitEdges.empty() && !localFrame_)
    {
        for (const io::osm::LoadedWay& edge : splitEdges)
        {
            if (edge.points.empty()) continue;
            if (const auto* firstGeo =
                    std::get_if<geo::GeographicCoords>(&edge.points.front().coords()))
            {
                localFrame_ = geo::SpatialReference::createLocalTangentPlane(*firstGeo);
                break;
            }
        }
    }

    if (localFrame_)
    {
        const fit2d::PipelineSettings cfg = fit2d::presetSettings(preset);
        layer.edges.reserve(splitEdges.size());

        for (const io::osm::LoadedWay& rawEdge : splitEdges)
        {
            std::vector<geom::Point2> localPts;
            localPts.reserve(rawEdge.points.size());
            for (const geo::GeoPoint& gp : rawEdge.points)
            {
                if (const auto localPt = gp.transform(localFrame_).toLocalPoint2())
                {
                    localPts.push_back(*localPt);
                }
            }
            if (localPts.size() < 2) continue;

            ImportedEdge imported{};
            imported.sourceWayId = rawEdge.wayId;
            imported.highwayTag  = rawEdge.highway;
            imported.nodeIds     = rawEdge.nodeIds;
            imported.localBounds = computeEdgeBounds(localPts);
            imported.fit         = fit2d::fitPolyline(localPts, cfg);
            imported.localPoints = std::move(localPts);
            layer.edges.push_back(std::move(imported));
        }
    }

    const LayerId id = layer.id;
    layers_.push_back(std::move(layer));
    return id;
}

bool Project::refitLayer(LayerId layerId, fit2d::SourcePreset preset)
{
    for (ReferenceLayer& layer : layers_)
    {
        if (layer.id != layerId) continue;
        layer.preset                      = preset;
        const fit2d::PipelineSettings cfg = fit2d::presetSettings(preset);
        for (ImportedEdge& edge : layer.edges)
        {
            if (edge.localPoints.size() < 2) continue;
            edge.fit = fit2d::fitPolyline(edge.localPoints, cfg);
        }
        return true;
    }
    return false;
}

bool Project::setLayerVisible(LayerId layerId, bool visible)
{
    for (ReferenceLayer& layer : layers_)
    {
        if (layer.id != layerId) continue;
        layer.visible = visible;
        return true;
    }
    return false;
}

bool Project::removeLayer(LayerId layerId)
{
    const auto it = std::find_if(
        layers_.begin(),
        layers_.end(),
        [layerId](const ReferenceLayer& layer) { return layer.id == layerId; });
    if (it == layers_.end()) return false;
    layers_.erase(it);
    return true;
}

const ReferenceLayer* Project::findLayer(LayerId layerId) const noexcept
{
    for (const ReferenceLayer& layer : layers_)
    {
        if (layer.id == layerId) return &layer;
    }
    return nullptr;
}

std::optional<doc::CorridorId> Project::promoteEdgeToCorridor(
    LayerId     layerId,
    std::size_t edgeIndex)
{
    const ReferenceLayer* layer = findLayer(layerId);
    if (layer == nullptr || edgeIndex >= layer->edges.size())
    {
        return std::nullopt;
    }

    const ImportedEdge& edge = layer->edges[edgeIndex];
    if (edge.fit.specs.empty())
    {
        return std::nullopt;
    }

    doc::ElementChain chain{
        edge.fit.startOrigin,
        edge.fit.startHeading,
        edge.fit.specs};

    doc::ExternalRef provenance{};
    provenance.source     = "osm";
    provenance.externalId = std::to_string(edge.sourceWayId);
    if (!edge.nodeIds.empty())
    {
        provenance.startNode = edge.nodeIds.front();
        provenance.endNode   = edge.nodeIds.back();
    }

    const doc::CorridorId newId = document_.nextCorridorId();
    session_.endVertexDrag();
    history_.execute(
        std::make_unique<doc::SetCorridorSourceCommand>(
            newId,
            std::nullopt,
            std::nullopt,
            doc::CorridorSource{std::move(chain)},
            std::move(provenance)),
        document_,
        store_,
        /*gestureOpen=*/false);
    return newId;
}

bool Project::promotePiCorridorToElements(doc::CorridorId corridorId)
{
    const auto currentSource = document_.sourceFor(corridorId);
    if (!currentSource || !std::holds_alternative<doc::PiChain>(*currentSource))
    {
        return false;
    }

    const auto compiled = document_.compiledFor(corridorId);
    if (!compiled || compiled->elements.empty())
    {
        return false;
    }

    const curve2d::Element& first = compiled->elements.front();
    doc::ElementChain       promoted{};
    promoted.startOrigin  = first.origin;
    promoted.startHeading = first.startHeading;
    promoted.specs.reserve(compiled->elements.size());
    for (const curve2d::Element& el : compiled->elements)
    {
        promoted.specs.push_back(specFromElement(el));
    }

    const auto currentRef = document_.externalRefFor(corridorId);
    session_.endVertexDrag();
    history_.execute(
        std::make_unique<doc::SetCorridorSourceCommand>(
            corridorId,
            *currentSource,
            currentRef,
            doc::CorridorSource{std::move(promoted)},
            currentRef),
        document_,
        store_,
        /*gestureOpen=*/false);
    return true;
}

bool Project::appendElementToChain(
    doc::CorridorId           corridorId,
    const fit2d::ElementSpec& spec)
{
    if (spec.length <= kMinSplitLength)
    {
        return false;
    }
    const auto currentSource = document_.sourceFor(corridorId);
    if (!currentSource)
    {
        return false;
    }
    const auto* chain = std::get_if<doc::ElementChain>(&*currentSource);
    if (chain == nullptr)
    {
        return false;
    }

    doc::ElementChain updated = *chain;
    updated.specs.push_back(spec);
    const auto currentRef = document_.externalRefFor(corridorId);

    session_.endVertexDrag();
    history_.execute(
        std::make_unique<doc::SetCorridorSourceCommand>(
            corridorId,
            *currentSource,
            currentRef,
            doc::CorridorSource{std::move(updated)},
            currentRef),
        document_,
        store_,
        /*gestureOpen=*/false);
    return true;
}

std::optional<doc::CorridorId> Project::splitElementChain(
    doc::CorridorId corridorId,
    std::size_t     elementIndex,
    units::Length   localOffset)
{
    const auto currentSource = document_.sourceFor(corridorId);
    if (!currentSource)
    {
        return std::nullopt;
    }
    const auto* chain = std::get_if<doc::ElementChain>(&*currentSource);
    if (chain == nullptr || elementIndex >= chain->specs.size())
    {
        return std::nullopt;
    }

    const fit2d::ElementSpec& target = chain->specs[elementIndex];
    if (localOffset <= kMinSplitLength || localOffset + kMinSplitLength >= target.length)
    {
        return std::nullopt;
    }

    const auto compiled = document_.compiledFor(corridorId);
    if (!compiled || elementIndex >= compiled->elements.size())
    {
        return std::nullopt;
    }

    const curve2d::Sample  splitSample = compiled->elements[elementIndex].evaluate(localOffset);
    const units::Curvature splitK      = splitSample.curvature;

    doc::ElementChain upstream{};
    upstream.startOrigin  = chain->startOrigin;
    upstream.startHeading = chain->startHeading;
    for (std::size_t idx = 0; idx != elementIndex; ++idx)
    {
        upstream.specs.push_back(chain->specs[idx]);
    }
    upstream.specs.push_back(fit2d::ElementSpec{
        target.kind,
        localOffset,
        target.startCurvature,
        splitK});

    doc::ElementChain downstream{};
    downstream.startOrigin  = splitSample.frame.origin;
    downstream.startHeading = splitSample.heading;
    downstream.specs.push_back(fit2d::ElementSpec{
        target.kind,
        target.length - localOffset,
        splitK,
        target.endCurvature});
    for (std::size_t idx = elementIndex + 1; idx != chain->specs.size(); ++idx)
    {
        downstream.specs.push_back(chain->specs[idx]);
    }

    const auto            currentRef   = document_.externalRefFor(corridorId);
    const doc::CorridorId downstreamId = document_.nextCorridorId();

    session_.endVertexDrag();
    history_.execute(
        std::make_unique<doc::SetCorridorSourceCommand>(
            corridorId,
            *currentSource,
            currentRef,
            doc::CorridorSource{std::move(upstream)},
            currentRef),
        document_,
        store_,
        /*gestureOpen=*/false);
    history_.execute(
        std::make_unique<doc::SetCorridorSourceCommand>(
            downstreamId,
            std::nullopt,
            std::nullopt,
            doc::CorridorSource{std::move(downstream)},
            std::nullopt),
        document_,
        store_,
        /*gestureOpen=*/true);
    return downstreamId;
}

fit2d::BridgeResult Project::mergeElementChains(
    doc::CorridorId             firstCorridor,
    doc::CorridorId             secondCorridor,
    const fit2d::BridgeOptions& options)
{
    fit2d::BridgeResult failed{};
    failed.status = fit2d::BridgeStatus::DegenerateInput;
    if (firstCorridor == secondCorridor)
    {
        return failed;
    }

    const auto srcA = document_.sourceFor(firstCorridor);
    const auto srcB = document_.sourceFor(secondCorridor);
    if (!srcA || !srcB)
    {
        return failed;
    }
    const auto* chainA = std::get_if<doc::ElementChain>(&*srcA);
    const auto* chainB = std::get_if<doc::ElementChain>(&*srcB);
    if (chainA == nullptr || chainB == nullptr)
    {
        return failed;
    }

    const auto compA = document_.compiledFor(firstCorridor);
    const auto compB = document_.compiledFor(secondCorridor);
    if (!compA || !compB || compA->elements.empty() || compB->elements.empty())
    {
        return failed;
    }

    const curve2d::Element& lastA        = compA->elements.back();
    const curve2d::Sample   endSampleA   = lastA.evaluate(lastA.length);
    const curve2d::Sample   startSampleB = compB->elements.front().evaluate(0.0 * metre);

    const fit2d::BoundaryState boundaryA{
        endSampleA.frame.origin,
        endSampleA.heading,
        endSampleA.curvature};
    const fit2d::BoundaryState boundaryB{
        startSampleB.frame.origin,
        startSampleB.heading,
        startSampleB.curvature};

    fit2d::BridgeResult bridge = fit2d::bridgeBoundaryStates(boundaryA, boundaryB, options);
    if (bridge.status != fit2d::BridgeStatus::Connected)
    {
        return bridge;
    }

    doc::ElementChain merged{};
    merged.startOrigin  = chainA->startOrigin;
    merged.startHeading = chainA->startHeading;
    for (const fit2d::ElementSpec& sp : chainA->specs)
    {
        appendCoalescedSpec(merged.specs, sp);
    }
    for (const fit2d::ElementSpec& sp : bridge.specs)
    {
        appendCoalescedSpec(merged.specs, sp);
    }
    for (const fit2d::ElementSpec& sp : chainB->specs)
    {
        appendCoalescedSpec(merged.specs, sp);
    }

    const auto refA = document_.externalRefFor(firstCorridor);
    const auto refB = document_.externalRefFor(secondCorridor);

    session_.endVertexDrag();
    history_.execute(
        std::make_unique<doc::SetCorridorSourceCommand>(
            firstCorridor,
            *srcA,
            refA,
            doc::CorridorSource{std::move(merged)},
            refA),
        document_,
        store_,
        /*gestureOpen=*/false);
    history_.execute(
        std::make_unique<doc::SetCorridorSourceCommand>(
            secondCorridor,
            *srcB,
            refB,
            std::nullopt,
            std::nullopt),
        document_,
        store_,
        /*gestureOpen=*/true);
    return bridge;
}

bool Project::setCorridorCrossSection(
    doc::CorridorId                               corridorId,
    std::optional<crosssection::CrossSectionSpec> spec)
{
    if (!document_.sourceFor(corridorId).has_value())
    {
        return false;
    }
    const auto before = document_.crossSectionFor(corridorId);
    session_.endVertexDrag();
    history_.execute(
        std::make_unique<doc::SetCrossSectionCommand>(
            corridorId,
            before,
            std::move(spec)),
        document_,
        store_,
        /*gestureOpen=*/false);
    return true;
}

bool Project::computeCorridorBanking(
    doc::CorridorId                    corridorId,
    const crosssection::BankingParams& params)
{
    const auto current  = document_.crossSectionFor(corridorId);
    const auto compiled = document_.compiledFor(corridorId);
    if (!current || !compiled || compiled->elements.empty())
    {
        return false;
    }

    crosssection::CrossSectionSpec updated = *current;
    updated.slopeKeys =
        crosssection::generateSuperelevationKeys(compiled->elements, params);
    return setCorridorCrossSection(corridorId, std::move(updated));
}

bool Project::upsertCorridorSlopeKey(
    doc::CorridorId                    corridorId,
    const crosssection::CrossSlopeKey& key)
{
    const auto current = document_.crossSectionFor(corridorId);
    if (!current)
    {
        return false;
    }

    crosssection::CrossSectionSpec updated = *current;
    crosssection::upsertCrossSlopeKey(updated, key);
    return setCorridorCrossSection(corridorId, std::move(updated));
}

bool Project::removeCorridorSlopeKey(
    doc::CorridorId corridorId,
    std::size_t     keyIndex)
{
    const auto current = document_.crossSectionFor(corridorId);
    if (!current)
    {
        return false;
    }

    crosssection::CrossSectionSpec updated = *current;
    if (!crosssection::removeCrossSlopeKey(updated, keyIndex))
    {
        return false;
    }
    return setCorridorCrossSection(corridorId, std::move(updated));
}

bool Project::upsertCorridorVerticalVertex(
    doc::CorridorId                 corridorId,
    const vprofile::VerticalVertex& vertex)
{
    if (!document_.sourceFor(corridorId).has_value())
    {
        return false;
    }

    const auto            before  = document_.verticalProfileFor(corridorId);
    vprofile::ProfileSpec updated = before ? *before : vprofile::ProfileSpec{};
    vprofile::upsertVerticalVertex(updated, vertex);

    session_.endVertexDrag();
    history_.execute(
        std::make_unique<doc::SetVerticalProfileCommand>(
            corridorId,
            before,
            std::optional<vprofile::ProfileSpec>{std::move(updated)}),
        document_,
        store_,
        /*gestureOpen=*/false);
    return true;
}

bool Project::removeCorridorVerticalVertex(
    doc::CorridorId corridorId,
    std::size_t     vertexIndex)
{
    const auto before = document_.verticalProfileFor(corridorId);
    if (!before)
    {
        return false;
    }

    vprofile::ProfileSpec updated = *before;
    if (!vprofile::removeVerticalVertex(updated, vertexIndex))
    {
        return false;
    }

    std::optional<vprofile::ProfileSpec> after;
    if (!updated.vertices.empty())
    {
        after = std::move(updated);
    }

    session_.endVertexDrag();
    history_.execute(
        std::make_unique<doc::SetVerticalProfileCommand>(
            corridorId,
            before,
            std::move(after)),
        document_,
        store_,
        /*gestureOpen=*/false);
    return true;
}

bool Project::assignCorridorMaterial(
    doc::CorridorId                   corridorId,
    const crosssection::SurfacePatch& patch)
{
    if (!document_.sourceFor(corridorId).has_value())
    {
        return false;
    }
    auto before = document_.materialPatchesFor(corridorId);
    auto after  = before;
    after.push_back(patch);

    const units::Station sLo = std::min(patch.sStart, patch.sEnd);
    const units::Station sHi = std::max(patch.sStart, patch.sEnd);
    session_.endVertexDrag();
    history_.execute(
        std::make_unique<doc::SetMaterialPatchesCommand>(
            corridorId,
            std::move(before),
            std::move(after),
            doc::DirtySpan{corridorId, sLo, sHi}),
        document_,
        store_,
        /*gestureOpen=*/false);
    return true;
}

bool Project::clearCorridorMaterials(doc::CorridorId corridorId)
{
    auto before = document_.materialPatchesFor(corridorId);
    if (before.empty())
    {
        return false;
    }
    units::Station sLo = std::min(before.front().sStart, before.front().sEnd);
    units::Station sHi = std::max(before.front().sStart, before.front().sEnd);
    for (const auto& p : before)
    {
        sLo = std::min(sLo, std::min(p.sStart, p.sEnd));
        sHi = std::max(sHi, std::max(p.sStart, p.sEnd));
    }
    session_.endVertexDrag();
        history_.execute(
        std::make_unique<doc::SetMaterialPatchesCommand>(
            corridorId,
            std::move(before),
            std::vector<crosssection::SurfacePatch>{},
            doc::DirtySpan{corridorId, sLo, sHi}),
        document_,
        store_,
        /*gestureOpen=*/false);

    return true;
}

} // namespace app
