#pragma once
#include <atomic>
#include <chain2d/chain.hpp>
#include <chain2d/vertex.hpp>
#include <crosssection/profile.hpp>
#include <cstddef>
#include <cstdint>
#include <doc/source.hpp>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <units/quantity.hpp>
#include <unordered_map>
#include <vector>
#include <vprofile/profile.hpp>

namespace doc
{

// Monotonic document version counter incremented on every published Snapshot.
using RevisionId = std::uint64_t;

// Local opaque handle identifying one continuous alignment corridor inside a Document.
// Never derived from external file IDs (which can collide, renumber, or split across
// junctions on re-import).
// Equivalent domain terms:
// - Civil / LandXML: <Alignment>
// - German RAL/RAA: "Achse" / "Trasse"
// - OpenDRIVE: <road>
using CorridorId = std::uint64_t;

// Optional provenance metadata linking a local CorridorId back to an upstream source
// record (e.g. an OSM way slice, an OpenDRIVE <road id>, or a LandXML alignment name).
// Kept separate from CorridorId so upstream renumbering or re-splitting never breaks
// selection handles or undo/redo history.
struct ExternalRef
{
    std::string                 source;     // Origin format tag (e.g. "osm", "xodr", "landxml")
    std::string                 externalId; // Upstream identifier (e.g. way ID or road ID)
    std::optional<std::int64_t> startNode;  // First OSM node ID when split at shared junctions
    std::optional<std::int64_t> endNode;    // Last OSM node ID when split at shared junctions
};

// Station range (chainage span; German: "Stationierungsbereich") invalidated by an edit,
// allowing downstream 3D profile, cross-section, or mesh builders to rebuild incrementally.
struct DirtySpan
{
    CorridorId     corridorId = 0;
    units::Station start{};
    units::Station end{};
};

// Immutable published state of one corridor captured inside a Snapshot.
// Readers (viewport renderers, inspectors, exporters) inspect CorridorState lock-free
// without touching mutable Document internals.
struct CorridorState
{
    CorridorId                 id              = 0;
    RevisionId                 contentRevision = 0;
    std::optional<ExternalRef> externalRef;

    // Populated when the corridor source is a corner-based PiChain; null for ElementChain.
    std::shared_ptr<const std::vector<chain2d::Vertex>> vertices;

    // Populated when the corridor source is a sequential ElementChain; null for PiChain.
    std::shared_ptr<const ElementChain> elementChain;

    // Optional cross-section / lateral profile ("Regelquerschnitt" / OpenDRIVE <lanes>);
    // null when the corridor is purely 2D horizontal.
    std::shared_ptr<const crosssection::CrossSectionSpec> crossSection;

    // Optional vertical profile ("Höhenplan" / OpenDRIVE <elevationProfile>);
    // null when the corridor stays flat at the anchor elevation.
    std::shared_ptr<const vprofile::ProfileSpec> verticalProfile;

    // Persistent surface material assignments ("Deckschicht" / OpenDRIVE <material>),
    // stored independently of CrossSectionSpec so template swaps keep patches intact.
    std::shared_ptr<const std::vector<crosssection::SurfacePatch>> materialPatches;

    // Unified evaluated horizontal geometry (<planView> elements, bounding boxes, owners)
    // produced regardless of whether the corridor started as PiChain or ElementChain.
    std::shared_ptr<const chain2d::Compiled> compiled;

    // Per-interior-seam continuity classification (G1 vs G2) for ElementChain corridors.
    std::vector<SeamContinuity> seams;

    // Non-fatal or blocking constraint diagnostics reported by the horizontal compiler.
    std::vector<chain2d::Issue> issues;
};

// Immutable point-in-time view of all corridors in a Document.
struct Snapshot
{
    RevisionId                                        revision = 0;
    std::vector<std::shared_ptr<const CorridorState>> corridors;
    std::vector<DirtySpan>                            dirtySpans;

    std::shared_ptr<const CorridorState> find(CorridorId id) const noexcept
    {
        for (const auto& c : corridors)
        {
            if (c && c->id == id) return c;
        }
        return nullptr;
    }
};

// Lock-free atomic pointer swap publishing immutable Snapshots from the editing thread
// to renderers and background readers.
class SnapshotStore
{
public:
    explicit SnapshotStore(std::shared_ptr<const Snapshot> initial) : current_(std::move(initial)) {}

    std::shared_ptr<const Snapshot> load() const noexcept
    {
        return current_.load(std::memory_order_acquire);
    }

    void publish(std::shared_ptr<const Snapshot> next) noexcept
    {
        current_.store(std::move(next), std::memory_order_release);
    }

private:
    std::atomic<std::shared_ptr<const Snapshot>> current_;
};

// Mutable authoritative workspace container holding corridor sources (PiChain or
// ElementChain), optional cross-sections, upstream provenance, and compiled geometry.
class Document
{
public:
    void setCompileMode(chain2d::CompileMode mode);

    chain2d::CompileMode compileMode() const noexcept { return compileMode_; }

    // Monotonic local ID allocators (never reused after deletion).
    CorridorId        nextCorridorId() noexcept;
    chain2d::VertexId nextVertexId() noexcept;

    // Source-level access used by undoable commands (e.g. SetCorridorSourceCommand)
    // when creating, replacing, promoting, or erasing whole corridors.
    std::optional<CorridorSource> sourceFor(CorridorId id) const;
    std::optional<ExternalRef>    externalRefFor(CorridorId id) const;
    void                          setSource(
                                 CorridorId                 id,
                                 CorridorSource             source,
                                 std::optional<ExternalRef> externalRef = std::nullopt);
    bool eraseCorridor(CorridorId id);

    // Optional cross-section / lateral profile (German: "Regelquerschnitt";
    // OpenDRIVE: <lanes> + <lateralProfile>) attached to one CorridorId.
    std::optional<crosssection::CrossSectionSpec> crossSectionFor(CorridorId id) const;
    void                                          setCrossSection(
                                                 CorridorId                                    id,
                                                 std::optional<crosssection::CrossSectionSpec> spec);

    // Optional vertical profile (German: "Höhenplan"; OpenDRIVE: <elevationProfile>)
    // attached to one CorridorId.
    std::optional<vprofile::ProfileSpec> verticalProfileFor(CorridorId id) const;
    void                                 setVerticalProfile(
                                        CorridorId                           id,
                                        std::optional<vprofile::ProfileSpec> spec);

    std::vector<crosssection::SurfacePatch> materialPatchesFor(CorridorId id) const;
    void                                    setMaterialPatches(
                                           CorridorId                              id,
                                           std::vector<crosssection::SurfacePatch> patches);

    // Corner-based PI (Point of Intersection; German: "Schnittpunkt / Winkelpunkt") accessors.
    // On ElementChain corridors these safely return empty spans / std::nullopt / false.
    std::span<const chain2d::Vertex> verticesFor(CorridorId id) const noexcept;
    std::optional<chain2d::Vertex>   findVertex(
          CorridorId        id,
          chain2d::VertexId vertexId) const noexcept;
    std::shared_ptr<const chain2d::Compiled> compiledFor(CorridorId id) const noexcept;

    bool setVertex(CorridorId id, const chain2d::Vertex& updated);
    bool insertVertex(CorridorId id, std::size_t index, const chain2d::Vertex& vertex);
    bool removeVertex(CorridorId id, chain2d::VertexId vertexId);

    std::shared_ptr<const Snapshot> buildSnapshot(std::vector<DirtySpan> dirtySpans = {});

private:
    struct Entry
    {
        CorridorSource                                source{PiChain{}};
        std::optional<ExternalRef>                    externalRef;
        std::optional<crosssection::CrossSectionSpec> crossSection;
        std::vector<crosssection::SurfacePatch>       materialPatches;
        std::optional<vprofile::ProfileSpec>          verticalProfile;
        std::shared_ptr<const chain2d::Compiled>      lastValidCompiled;
        std::vector<SeamContinuity>                   seams;
        std::vector<chain2d::Issue>                   issues;
        std::shared_ptr<const CorridorState>          cachedState;
        bool                                          dirty = true;
    };

    void recompile(CorridorId id);

    RevisionId                            revision_       = 0;
    CorridorId                            nextCorridorId_ = 1;
    chain2d::VertexId                     nextVertexId_   = 1;
    chain2d::CompileMode                  compileMode_    = chain2d::CompileMode::Strict;
    std::unordered_map<CorridorId, Entry> entries_;
};

} // namespace doc
