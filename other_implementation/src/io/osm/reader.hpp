#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include <geo/spatial.hpp>

namespace io::osm {

struct LoadedWay {
    std::int64_t wayId = 0;
    std::string highway;
    std::vector<std::int64_t> nodeIds;
    std::vector<geo::GeoPoint> points;
};

// Reads .osm, .osm.pbf, .osm.gz, or .osm.bz2 ways tagged with `highway`.
// Every returned GeoPoint is tagged with geo::SpatialReference::wgs84().
std::vector<LoadedWay> loadHighwayWays(const std::filesystem::path& filePath);

// Splits ways at any interior node shared by >= 2 way references (junctions / T-splits)
// so every resulting edge runs cleanly from junction node to junction node.
std::vector<LoadedWay> splitAtSharedNodes(const std::vector<LoadedWay>& ways);

} // namespace io::osm
