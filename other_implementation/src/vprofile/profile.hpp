#pragma once
#include <cstddef>
#include <vector>

#include <units/quantity.hpp>

namespace vprofile {

// One vertical grade-break anchor along horizontal station `s` (independent of
// horizontal element boundaries).
// Equivalent domain terms:
// - Civil / Survey: PVI (Point of Vertical Intersection)
// - German RAL / RAA: "Tangentenschnittpunkt / Gefällewechsel" with
//   Ausrundungshalbmesser H (H_K for crest / Kuppe, H_W for sag / Wanne)
struct VerticalVertex {
    units::Station   station{};
    units::Elevation elevation{};
    units::Length    radius{}; // Rounding radius H [m]; 0 = sharp grade break
};

// One compiled quadratic elevation span matching OpenDRIVE's
// <elevation s="..." a="..." b="..." c="..." d="0"/> record:
//   z(u) = a + b * u + c * u^2,  u = s - startStation
struct ElevationSpan {
    units::Station   startStation{};
    units::Length    length{};
    units::Elevation a{};      // Elevation at startStation [m]
    double           b = 0.0;  // Entry grade dz/ds [m/m]
    double           c = 0.0;  // Half vertical curvature d^2z/(2 ds^2) [1/m]
};
struct ElevationSample {
    units::Elevation elevation{};
    double           grade = 0.0; // Longitudinal slope dz/ds [m/m]
};

// Optional vertical profile ("Höhenplan" / OpenDRIVE <elevationProfile>)
// attached to one CorridorId.
struct ProfileSpec {
    std::vector<VerticalVertex> vertices; // Sorted ascending by station
};

// Inserts or updates a PVI at `vertex.station` (replacing any key within 1 mm).
void upsertVerticalVertex(ProfileSpec& spec, const VerticalVertex& vertex);

// Removes the PVI at `index` if valid.
bool removeVerticalVertex(ProfileSpec& spec, std::size_t index);

// Compiles PVIs into consecutive quadratic spans (automatically clamping
// tangent lengths when neighboring vertical curves would overlap).
std::vector<ElevationSpan> compileProfile(const ProfileSpec& spec);

// Evaluates (elevation, grade) at any station `s` along the reference line.
ElevationSample sampleElevation(
    const ProfileSpec& spec,
    units::Station station,
    units::Elevation fallbackElevation);

} // namespace vprofile
