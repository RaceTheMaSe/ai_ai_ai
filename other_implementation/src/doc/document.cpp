#include <algorithm>
#include <cstddef>
#include <doc/snapshot.hpp>
#include <utility>
#include <variant>

namespace doc
{
namespace
{

using mp_units::si::metre;

// Extra padding around each compiled horizontal element's axis-aligned bounding box
// (German: "Hüllrechteck") so inverse point-to-curve queries capture near hits reliably.
constexpr units::Length kBoundsMargin = 8.0 * metre;

} // namespace

void Document::setCompileMode(chain2d::CompileMode mode)
{
    if (compileMode_ == mode) return;
    compileMode_ = mode;
    for (auto& [id, _] : entries_)
    {
        recompile(id);
    }
}

CorridorId Document::nextCorridorId() noexcept
{
    return nextCorridorId_++;
}

chain2d::VertexId Document::nextVertexId() noexcept
{
    return nextVertexId_++;
}

std::optional<CorridorSource> Document::sourceFor(CorridorId id) const
{
    const auto it = entries_.find(id);
    if (it == entries_.end()) return std::nullopt;
    return it->second.source;
}

std::optional<ExternalRef> Document::externalRefFor(CorridorId id) const
{
    const auto it = entries_.find(id);
    if (it == entries_.end()) return std::nullopt;
    return it->second.externalRef;
}

void Document::setSource(
    CorridorId                 id,
    CorridorSource             source,
    std::optional<ExternalRef> externalRef)
{
    Entry& entry      = entries_[id];
    entry.source      = std::move(source);
    entry.externalRef = std::move(externalRef);
    nextCorridorId_   = std::max(nextCorridorId_, id + 1);

    // Keep the vertex ID allocator ahead of any restored PiChain vertex handles
    // (e.g. after undo/redo of a corridor promotion or file reload).
    if (const auto* pi = std::get_if<PiChain>(&entry.source))
    {
        for (const chain2d::Vertex& v : pi->vertices)
        {
            nextVertexId_ = std::max(nextVertexId_, v.id + 1);
        }
    }

    recompile(id);
}

bool Document::eraseCorridor(CorridorId id)
{
    return entries_.erase(id) != 0;
}

std::span<const chain2d::Vertex> Document::verticesFor(CorridorId id) const noexcept
{
    const auto it = entries_.find(id);
    if (it == entries_.end()) return {};
    const auto* pi = std::get_if<PiChain>(&it->second.source);
    return (pi != nullptr) ? std::span<const chain2d::Vertex>{pi->vertices} : std::span<const chain2d::Vertex>{};
}

std::optional<chain2d::Vertex> Document::findVertex(
    CorridorId        id,
    chain2d::VertexId vertexId) const noexcept
{
    for (const chain2d::Vertex& v : verticesFor(id))
    {
        if (v.id == vertexId) return v;
    }
    return std::nullopt;
}

std::shared_ptr<const chain2d::Compiled> Document::compiledFor(CorridorId id) const noexcept
{
    const auto it = entries_.find(id);
    return (it == entries_.end()) ? nullptr : it->second.lastValidCompiled;
}

void Document::recompile(CorridorId id)
{
    Entry&                      entry = entries_[id];
    std::vector<SeamContinuity> seams;
    chain2d::Compiled           fresh =
        compileSource(entry.source, kBoundsMargin, compileMode_, &seams);

    entry.issues = fresh.issues;
    entry.seams  = std::move(seams);
    if (fresh.valid() || !entry.lastValidCompiled)
    {
        entry.lastValidCompiled =
            std::make_shared<const chain2d::Compiled>(std::move(fresh));
    }
    entry.dirty = true;
}

bool Document::setVertex(CorridorId id, const chain2d::Vertex& updated)
{
    const auto it = entries_.find(id);
    if (it == entries_.end()) return false;
    auto* pi = std::get_if<PiChain>(&it->second.source);
    if (pi == nullptr) return false;

    for (chain2d::Vertex& v : pi->vertices)
    {
        if (v.id == updated.id)
        {
            v = updated;
            recompile(id);
            return true;
        }
    }
    return false;
}

bool Document::insertVertex(
    CorridorId             id,
    std::size_t            index,
    const chain2d::Vertex& vertex)
{
    Entry& entry = entries_[id];
    auto*  pi    = std::get_if<PiChain>(&entry.source);
    if (pi == nullptr) return false;

    const std::size_t slot = std::min(index, pi->vertices.size());
    pi->vertices.insert(
        pi->vertices.begin() + static_cast<std::ptrdiff_t>(slot),
        vertex);
    nextVertexId_ = std::max(nextVertexId_, vertex.id + 1);
    recompile(id);
    return true;
}

bool Document::removeVertex(CorridorId id, chain2d::VertexId vertexId)
{
    const auto it = entries_.find(id);
    if (it == entries_.end()) return false;
    auto* pi = std::get_if<PiChain>(&it->second.source);
    if (pi == nullptr) return false;

    auto&      verts = pi->vertices;
    const auto vIt   = std::find_if(
        verts.begin(),
        verts.end(),
        [vertexId](const chain2d::Vertex& v) { return v.id == vertexId; });
    if (vIt == verts.end()) return false;

    verts.erase(vIt);
    recompile(id);
    return true;
}

std::shared_ptr<const Snapshot> Document::buildSnapshot(std::vector<DirtySpan> dirtySpans)
{
    auto next        = std::make_shared<Snapshot>();
    next->revision   = ++revision_;
    next->dirtySpans = std::move(dirtySpans);
    next->corridors.reserve(entries_.size());

    for (auto& [id, entry] : entries_)
    {
        if (!entry.dirty && entry.cachedState)
        {
            next->corridors.push_back(entry.cachedState);
            continue;
        }

        auto state             = std::make_shared<CorridorState>();
        state->id              = id;
        state->contentRevision = next->revision;
        state->externalRef     = entry.externalRef;

        if (const auto* pi = std::get_if<PiChain>(&entry.source))
        {
            state->vertices =
                std::make_shared<const std::vector<chain2d::Vertex>>(pi->vertices);
        }
        else if (const auto* elemChain = std::get_if<ElementChain>(&entry.source))
        {
            state->elementChain =
                std::make_shared<const ElementChain>(*elemChain);
        }

        if (entry.crossSection.has_value())
        {
            state->crossSection =
                std::make_shared<const crosssection::CrossSectionSpec>(
                    *entry.crossSection);
        }

        if (entry.verticalProfile.has_value())
        {
            state->verticalProfile =
                std::make_shared<const vprofile::ProfileSpec>(
                    *entry.verticalProfile);
        }

        if (!entry.materialPatches.empty())
        {
            state->materialPatches =
                std::make_shared<const std::vector<crosssection::SurfacePatch>>(
                    entry.materialPatches);
        }

        state->compiled   = entry.lastValidCompiled;
        state->seams      = entry.seams;
        state->issues     = entry.issues;
        entry.cachedState = state;
        entry.dirty       = false;
        next->corridors.push_back(std::move(state));
    }
    return next;
}

std::optional<crosssection::CrossSectionSpec> Document::crossSectionFor(
    CorridorId id) const
{
    const auto it = entries_.find(id);
    if (it == entries_.end()) return std::nullopt;
    return it->second.crossSection;
}

void Document::setCrossSection(
    CorridorId                                    id,
    std::optional<crosssection::CrossSectionSpec> spec)
{
    const auto it = entries_.find(id);
    if (it == entries_.end()) return;
    it->second.crossSection = std::move(spec);
    it->second.dirty        = true;
}

std::optional<vprofile::ProfileSpec> Document::verticalProfileFor(
    CorridorId id) const
{
    const auto it = entries_.find(id);
    if (it == entries_.end()) return std::nullopt;
    return it->second.verticalProfile;
}

void Document::setVerticalProfile(
    CorridorId                           id,
    std::optional<vprofile::ProfileSpec> spec)
{
    const auto it = entries_.find(id);
    if (it == entries_.end()) return;
    it->second.verticalProfile = std::move(spec);
    it->second.dirty           = true;
}

std::vector<crosssection::SurfacePatch> Document::materialPatchesFor(
    CorridorId id) const
{
    const auto it = entries_.find(id);
    if (it == entries_.end()) return {};
    return it->second.materialPatches;
}

void Document::setMaterialPatches(
    CorridorId                              id,
    std::vector<crosssection::SurfacePatch> patches)
{
    const auto it = entries_.find(id);
    if (it == entries_.end()) return;
    it->second.materialPatches = std::move(patches);
    it->second.dirty           = true;
}

} // namespace doc
