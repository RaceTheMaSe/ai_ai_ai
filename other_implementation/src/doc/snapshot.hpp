#pragma once
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <unordered_map>
#include <vector>

#include <chain2d/chain.hpp>
#include <chain2d/vertex.hpp>
#include <units/quantity.hpp>

namespace doc {

using RevisionId = std::uint64_t;
using CorridorId = std::uint64_t;

struct DirtySpan {
    CorridorId corridorId = 0;
    units::Station start{};
    units::Station end{};
};

struct CorridorState {
    CorridorId id = 0;
    RevisionId contentRevision = 0;
    std::shared_ptr<const std::vector<chain2d::Vertex>> vertices;
    std::shared_ptr<const chain2d::Compiled> compiled;
    std::vector<chain2d::Issue> issues;
};

struct Snapshot {
    RevisionId revision = 0;
    std::vector<std::shared_ptr<const CorridorState>> corridors;
    std::vector<DirtySpan> dirtySpans;

    std::shared_ptr<const CorridorState> find(CorridorId id) const noexcept {
        for (const auto& c : corridors) {
            if (c && c->id == id) return c;
        }
        return nullptr;
    }
};

class SnapshotStore {
public:
    explicit SnapshotStore(std::shared_ptr<const Snapshot> initial)
        : current_(std::move(initial)) {}

    std::shared_ptr<const Snapshot> load() const noexcept {
        return current_.load(std::memory_order_acquire);
    }

    void publish(std::shared_ptr<const Snapshot> next) noexcept {
        current_.store(std::move(next), std::memory_order_release);
    }

private:
    std::atomic<std::shared_ptr<const Snapshot>> current_;
};

class Document {
public:
    void setCompileMode(chain2d::CompileMode mode);
    chain2d::CompileMode compileMode() const noexcept { return compileMode_; }

    chain2d::VertexId nextVertexId() noexcept;
    std::span<const chain2d::Vertex> verticesFor(CorridorId id) const noexcept;
    std::optional<chain2d::Vertex> findVertex(
        CorridorId id,
        chain2d::VertexId vertexId) const noexcept;
    std::shared_ptr<const chain2d::Compiled> compiledFor(CorridorId id) const noexcept;

    bool setVertex(CorridorId id, const chain2d::Vertex& updated);
    bool insertVertex(CorridorId id, std::size_t index, const chain2d::Vertex& vertex);
    bool removeVertex(CorridorId id, chain2d::VertexId vertexId);

    std::shared_ptr<const Snapshot> buildSnapshot(std::vector<DirtySpan> dirtySpans = {});

private:
    struct Entry {
        std::vector<chain2d::Vertex> vertices;
        std::shared_ptr<const chain2d::Compiled> lastValidCompiled;
        std::vector<chain2d::Issue> issues;
        std::shared_ptr<const CorridorState> cachedState;
        bool dirty = true;
    };

    void recompile(CorridorId id);

    RevisionId revision_ = 0;
    chain2d::VertexId nextVertexId_ = 1;
    chain2d::CompileMode compileMode_ = chain2d::CompileMode::Strict;
    std::unordered_map<CorridorId, Entry> entries_;
};

} // namespace doc
