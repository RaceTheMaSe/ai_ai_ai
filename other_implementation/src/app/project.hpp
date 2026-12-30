#pragma once
#include <crosssection/profile.hpp>
#include <cstddef>
#include <cstdint>
#include <curve2d/element.hpp>
#include <doc/history.hpp>
#include <doc/snapshot.hpp>
#include <editor/session.hpp>
#include <filesystem>
#include <fit2d/connect.hpp>
#include <fit2d/pipeline.hpp>
#include <geo/spatial.hpp>
#include <geom/point.hpp>
#include <io/osm/reader.hpp>
#include <memory>
#include <optional>
#include <string>
#include <units/quantity.hpp>
#include <vector>
#include <vprofile/profile.hpp>

namespace app
{

// Local opaque handle identifying one read-only imported reference layer inside Project.
// Equivalent domain terms:
// - GIS / QGIS: vector reference layer
// - CAD (AutoCAD / MicroStation): read-only Xref / reference attachment
using LayerId = std::uint64_t;

// Single junction-to-junction polyline edge extracted from an upstream source
// (e.g. an OSM way split at shared junction nodes) together with its fitted
// horizontal element approximation in Project::localFrame().
// Equivalent domain terms:
// - Road graph / OpenDRIVE: road link / edge between junctions
// - German RAL/RAA: "Streckenabschnitt" between "Knotenpunkten"
struct ImportedEdge
{
    std::int64_t              sourceWayId = 0; // Upstream OSM way ID (shared across split slices)
    std::string               highwayTag;      // Upstream classification tag (e.g. "residential", "primary")
    std::vector<std::int64_t> nodeIds;         // Ordered upstream node IDs (first/last = junction anchors)
    std::vector<geom::Point2> localPoints;     // Projected once into Project::localFrame() [m]
    curve2d::Bounds           localBounds{};   // Padded 2D axis-aligned bounding box ("Hüllrechteck")
    fit2d::PipelineResult     fit;             // Fitted Line / Arc / Clothoid element sequence
};

// Collection of read-only ImportedEdge records imported from one file under a shared
// fitting preset. Reference layers stay immutable while editing; individual edges are
// promoted explicitly into editable Document corridors when needed.
struct ReferenceLayer
{
    LayerId                   id = 0;
    std::string               name;
    bool                      visible = true;
    fit2d::SourcePreset       preset  = fit2d::SourcePreset::Osm;
    std::vector<ImportedEdge> edges;
};

// Headless workspace root owning:
// 1. The single scene-wide local tangent plane (LTP / topocentric ENU) anchor
//    (equivalent to osgEarth's local-to-world tangent frame).
// 2. Read-only imported ReferenceLayer overlays.
// 3. Authoritative editable corridors (doc::Document, SnapshotStore, History, Session).
class Project
{
public:
    Project();

    const std::shared_ptr<const geo::SpatialReference>& localFrame() const noexcept
    {
        return localFrame_;
    }

    void setLocalAnchor(const geo::GeographicCoords& anchor);

    LayerId importOsmLayer(
        const std::filesystem::path& filePath,
        fit2d::SourcePreset          preset = fit2d::SourcePreset::Osm);
    bool refitLayer(LayerId layerId, fit2d::SourcePreset preset);
    bool setLayerVisible(LayerId layerId, bool visible);
    bool removeLayer(LayerId layerId);

    const std::vector<ReferenceLayer>& referenceLayers() const noexcept
    {
        return layers_;
    }

    const ReferenceLayer* findLayer(LayerId layerId) const noexcept;

    std::optional<doc::CorridorId> promoteEdgeToCorridor(
        LayerId     layerId,
        std::size_t edgeIndex);
    bool promotePiCorridorToElements(doc::CorridorId corridorId);

    bool appendElementToChain(
        doc::CorridorId           corridorId,
        const fit2d::ElementSpec& spec);
    std::optional<doc::CorridorId> splitElementChain(
        doc::CorridorId corridorId,
        std::size_t     elementIndex,
        units::Length   localOffset);
    fit2d::BridgeResult mergeElementChains(
        doc::CorridorId             firstCorridor,
        doc::CorridorId             secondCorridor,
        const fit2d::BridgeOptions& options = fit2d::defaultBridgeOptions());

    // Attaches, replaces, or clears an optional cross-section ("Regelquerschnitt" /
    // OpenDRIVE <lanes>) on one corridor via doc::SetCrossSectionCommand (undoable).
    bool setCorridorCrossSection(
        doc::CorridorId                               corridorId,
        std::optional<crosssection::CrossSectionSpec> spec);

    // Derives superelevation keys ("Querneigungsband" / OpenDRIVE <superelevation>)
    // from the corridor's compiled horizontal elements via doc::SetCrossSectionCommand.
    bool computeCorridorBanking(
        doc::CorridorId                    corridorId,
        const crosssection::BankingParams& params =
            crosssection::defaultBankingParams());

    // Inserts or updates a cross-slope key at any arbitrary station along the
    // reference line (independent of horizontal element boundaries).
    bool upsertCorridorSlopeKey(
        doc::CorridorId                    corridorId,
        const crosssection::CrossSlopeKey& key);

    // Removes the cross-slope key at `keyIndex` from the corridor's cross-section.
    bool removeCorridorSlopeKey(
        doc::CorridorId corridorId,
        std::size_t     keyIndex);

    // Inserts or updates a vertical PVI ("Gefällewechsel" with rounding radius H)
    // at any station along the reference line via doc::SetVerticalProfileCommand.
    bool upsertCorridorVerticalVertex(
        doc::CorridorId                 corridorId,
        const vprofile::VerticalVertex& vertex);

    // Removes the vertical PVI at `vertexIndex` (clearing the profile when empty).
    bool removeCorridorVerticalVertex(
        doc::CorridorId corridorId,
        std::size_t     vertexIndex);

    bool assignCorridorMaterial(
        doc::CorridorId                   corridorId,
        const crosssection::SurfacePatch& patch);
    bool clearCorridorMaterials(doc::CorridorId corridorId);

    doc::Document& document() noexcept { return document_; }

    const doc::Document& document() const noexcept { return document_; }

    doc::SnapshotStore& snapshots() noexcept { return store_; }

    const doc::SnapshotStore& snapshots() const noexcept { return store_; }

    doc::History& history() noexcept { return history_; }

    const doc::History& history() const noexcept { return history_; }

    editor::Session& session() noexcept { return session_; }

    const editor::Session& session() const noexcept { return session_; }

private:
    std::shared_ptr<const geo::SpatialReference> localFrame_;
    LayerId                                      nextLayerId_ = 1;
    std::vector<ReferenceLayer>                  layers_;

    doc::Document      document_;
    doc::SnapshotStore store_;
    doc::History       history_;
    editor::Session    session_;
};

} // namespace app
