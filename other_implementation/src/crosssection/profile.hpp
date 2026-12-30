#pragma once
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include <curve2d/element.hpp>
#include <geom/point.hpp>
#include <units/quantity.hpp>

namespace crosssection {

// Semantic classification of one lateral band stepping outward from the
// alignment reference line (t = 0).
// Equivalent domain terms:
// - OpenDRIVE: <lane type="..."> inside <laneSection>
// - German RAL / RAA / RASt: "Querschnittselement"
enum class LaneKind : std::uint8_t {
    Driving,  // Travel lane (German: "Fahrstreifen"; OpenDRIVE: "driving")
    Shoulder, // Paved/unpaved shoulder (German: "Seitenstreifen"; OpenDRIVE: "shoulder")
    Curb,     // Curb strip (German: "Bordstein"; OpenDRIVE: "curb")
    Sidewalk, // Pedestrian path (German: "Gehweg"; OpenDRIVE: "sidewalk")
    Median    // Central reserve half-width (German: "Mittelstreifen"; OpenDRIVE: "median")
};

// Built-in fixed-width cross-section templates (German: "Regelquerschnitt / RQ").
enum class CrossSectionTemplate : std::uint8_t {
    RuralSingleCarriageway, // RQ 11-style: 3.50 m driving + 1.50 m shoulder per side
    UrbanTwoLane,           // RASt-style: 3.25 m driving + 0.15 m curb + 2.00 m sidewalk per side
    DividedFourLane         // RQ 21-style: 0.50 m half-median + 2 x 3.50 m driving + 2.00 m shoulder
};

// Road surface material classification (German ZTV Asphalt / Pflaster: "Deckschicht";
// OpenDRIVE: <lane><material sOffset="..." surface="..."/>).
enum class SurfaceMaterial : std::uint8_t {
    Asphalt,     // Bituminous wearing course (German: "Asphalt")
    Concrete,    // Rigid concrete pavement (German: "Beton")
    Cobblestone, // Sett / block paving (German: "Pflaster")
    Gravel       // Unbound crushed aggregate (German: "Schotter")
};
// One fixed-width lateral band ordered from the reference line (t = 0) outward.
struct LaneBand {
    LaneKind      kind = LaneKind::Driving;
    units::Length width{};
};

// Whole-half-width cross-slope key at an arbitrary horizontal station `s`
// (German: "Querneigungsband" knot inside a "Verwindungsstrecke";
// OpenDRIVE: <superelevation s="...">). Keys are independent of horizontal
// element boundaries and may sit anywhere along the reference line.
// Sign convention: negative slopes fall outward from t = 0
// (e.g. -0.025 = -2.5% symmetric roof crown / "Dachprofil").
struct CrossSlopeKey {
    units::Station    station{};
    units::CrossSlope leftSlope{};  // Applied outward along +frame.left
    units::CrossSlope rightSlope{}; // Applied outward along -frame.left
};

struct CrossSlopeSample {
    units::CrossSlope left{};
    units::CrossSlope right{};
};

// Persistent material assignment over [sStart, sEnd] and an optional lateral scope.
// Later entries override earlier overlapping ones ("painter's order"), matching
// localized repairs and utility trench cuts.
struct SurfacePatch {
    units::Station  sStart{};
    units::Station  sEnd{};
    bool            hasLateralFilter = false;
    bool            byLaneIndex = false; // true = band indices on one side; false = [tMin, tMax]
    bool            leftSide = true;
    std::size_t     firstBand = 0;
    std::size_t     lastBand = 0;
    units::Length   tMin{};
    units::Length   tMax{};
    SurfaceMaterial material = SurfaceMaterial::Asphalt;
};

// Design parameters for deriving superelevation keys ("Kurvenüberhöhung").
struct BankingParams {
    units::CrossSlope crownSlope{};     // Normal straight fall (default -0.025 = -2.5%)
    units::CrossSlope maxBankSlope{};   // Max banking magnitude (default 0.070 = 7.0%)
    units::Curvature  fullBankKappa{};  // Curvature reaching maxBankSlope (default 0.005 rad/m)
    units::Curvature  straightKappa{};  // |kappa| below this keeps symmetric crown
};

// Complete cross-section definition attached optionally to one CorridorId.
struct CrossSectionSpec {
    std::vector<LaneBand>      leftBands;  // Inner-to-outer along +frame.left
    std::vector<LaneBand>      rightBands; // Inner-to-outer along -frame.left
    std::vector<CrossSlopeKey> slopeKeys;  // Sorted ascending by station (free of element bounds)
};

// One evaluated lateral strip sample across station `s`, carrying 3D boundary
// points from inner edge to outer edge on one side of the reference line.
struct SideStripSample {
    std::vector<geom::Point3> edges; // size == bands.size() + 1 (edges[0] sits at t = 0)
};
CrossSectionSpec makeTemplate(CrossSectionTemplate kind);
BankingParams defaultBankingParams() noexcept;

// Computes target (leftSlope, rightSlope) for a signed horizontal curvature `kappa`.
CrossSlopeSample slopeForCurvature(
    units::Curvature kappa,
    const BankingParams& params = defaultBankingParams()) noexcept;

// Seeds station keys at the start/end of compiled horizontal elements as a convenient
// starting point; returned keys remain free-floating stations editable anywhere.
std::vector<CrossSlopeKey> generateSuperelevationKeys(
    std::span<const curve2d::Element> elements,
    const BankingParams& params = defaultBankingParams());

// Inserts or updates a key at an arbitrary station (replacing any existing key within 1 mm)
// while keeping `spec.slopeKeys` sorted ascending by station.
void upsertCrossSlopeKey(CrossSectionSpec& spec, const CrossSlopeKey& key);

// Removes the key at `index` if in range.
bool removeCrossSlopeKey(CrossSectionSpec& spec, std::size_t index);

// Evaluates (leftSlope, rightSlope) at any station `s` along the reference line.
CrossSlopeSample sampleCrossSlope(
    const CrossSectionSpec& spec,
    units::Station station) noexcept;

// Evaluates 3D edge points on both sides of `horizontalSample` at reference elevation `refZ`.
void evaluateCrossSection(
    const CrossSectionSpec& spec,
    const curve2d::Sample& horizontalSample,
    units::Elevation refZ,
    SideStripSample& outLeft,
    SideStripSample& outRight);

} // namespace crosssection
