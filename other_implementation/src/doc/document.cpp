#include <doc/snapshot.hpp>

#include <algorithm>
#include <cstddef>
#include <utility>

namespace doc {
namespace {

using mp_units::si::metre;

} // namespace

void Document::setCompileMode(chain2d::CompileMode mode) {
    if (compileMode_ == mode) return;
    compileMode_ = mode;
    for (auto& [id, _] : entries_) {
        recompile(id);
    }
}

chain2d::VertexId Document::nextVertexId() noexcept {
    return nextVertexId_++;
}

std::span<const chain2d::Vertex> Document::verticesFor(CorridorId id) const noexcept {
    const auto it = entries_.find(id);
    if (it == entries_.end()) return {};
    return it->second.vertices;
}

std::optional<chain2d::Vertex> Document::findVertex(
    CorridorId id,
    chain2d::VertexId vertexId) const noexcept
{
    for (const chain2d::Vertex& v : verticesFor(id)) {
        if (v.id == vertexId) return v;
    }
    return std::nullopt;
}

std::shared_ptr<const chain2d::Compiled> Document::compiledFor(CorridorId id) const noexcept {
    const auto it = entries_.find(id);
    return (it == entries_.end()) ? nullptr : it->second.lastValidCompiled;
}

void Document::recompile(CorridorId id) {
    Entry& entry = entries_[id];
    chain2d::Compiled fresh = chain2d::compile(entry.vertices, 8.0 * metre, compileMode_);
    entry.issues = fresh.issues;
    if (fresh.valid() || !entry.lastValidCompiled) {
        entry.lastValidCompiled = std::make_shared<const chain2d::Compiled>(std::move(fresh));
    }
    entry.dirty = true;
}

bool Document::setVertex(CorridorId id, const chain2d::Vertex& updated) {
    const auto it = entries_.find(id);
    if (it == entries_.end()) return false;
    for (chain2d::Vertex& v : it->second.vertices) {
        if (v.id == updated.id) {
            v = updated;
            recompile(id);
            return true;
        }
    }
    return false;
}

bool Document::insertVertex(CorridorId id, std::size_t index, const chain2d::Vertex& vertex) {
    Entry& entry = entries_[id];
    const std::size_t slot = std::min(index, entry.vertices.size());
    entry.vertices.insert(entry.vertices.begin() + static_cast<std::ptrdiff_t>(slot), vertex);
    nextVertexId_ = std::max(nextVertexId_, vertex.id + 1);
    recompile(id);
    return true;
}

bool Document::removeVertex(CorridorId id, chain2d::VertexId vertexId) {
    const auto it = entries_.find(id);
    if (it == entries_.end()) return false;
    auto& verts = it->second.vertices;
    const auto vIt = std::find_if(verts.begin(), verts.end(),
        [vertexId](const chain2d::Vertex& v) { return v.id == vertexId; });
    if (vIt == verts.end()) return false;
    verts.erase(vIt);
    recompile(id);
    return true;
}

std::shared_ptr<const Snapshot> Document::buildSnapshot(std::vector<DirtySpan> dirtySpans) {
    auto next = std::make_shared<Snapshot>();
    next->revision = ++revision_;
    next->dirtySpans = std::move(dirtySpans);
    next->corridors.reserve(entries_.size());

    for (auto& [id, entry] : entries_) {
        if (!entry.dirty && entry.cachedState) {
            next->corridors.push_back(entry.cachedState);
            continue;
        }
        auto state = std::make_shared<CorridorState>();
        state->id = id;
        state->contentRevision = next->revision;
        state->vertices = std::make_shared<const std::vector<chain2d::Vertex>>(entry.vertices);
        state->compiled = entry.lastValidCompiled;
        state->issues = entry.issues;
        entry.cachedState = state;
        entry.dirty = false;
        next->corridors.push_back(std::move(state));
    }
    return next;
}

} // namespace doc
