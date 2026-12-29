#include <io/osm/reader.hpp>

#include <cstddef>
#include <memory>
#include <unordered_map>
#include <utility>

#include <osmium/handler.hpp>
#include <osmium/handler/node_locations_for_ways.hpp>
#include <osmium/index/map/flex_mem.hpp>
#include <osmium/io/any_input.hpp>
#include <osmium/visitor.hpp>

namespace io::osm {
namespace {

using mp_units::angular::degree;
using mp_units::si::metre;
using Index = osmium::index::map::FlexMem<osmium::unsigned_object_id_type, osmium::Location>;
using LocationHandler = osmium::handler::NodeLocationsForWays<Index>;

struct WayCollector final : osmium::handler::Handler {
    std::shared_ptr<const geo::SpatialReference> wgs84 = geo::SpatialReference::wgs84();
    std::vector<LoadedWay> ways;

    void way(const osmium::Way& w) {
        const char* hw = w.tags()["highway"];
        if (!hw) return;

        LoadedWay out{};
        out.wayId = w.id();
        out.highway = hw;
        out.nodeIds.reserve(w.nodes().size());
        out.points.reserve(w.nodes().size());

        for (const osmium::NodeRef& ref : w.nodes()) {
            const osmium::Location loc = ref.location();
            if (!loc.valid()) continue;
            out.nodeIds.push_back(ref.ref());
            out.points.emplace_back(
                wgs84,
                geo::GeographicCoords{
                    units::origin::latitude + loc.lat() * degree,
                    units::origin::longitude + loc.lon() * degree,
                    units::origin::elevation + 0.0 * metre
                });
        }

        if (out.points.size() >= 2) {
            ways.push_back(std::move(out));
        }
    }
};

} // namespace

std::vector<LoadedWay> loadHighwayWays(const std::filesystem::path& filePath) {
    Index index;
    LocationHandler locHandler{index};
    locHandler.ignore_errors();

    WayCollector collector{};
    osmium::io::Reader reader{
        filePath.string(),
        osmium::osm_entity_bits::node | osmium::osm_entity_bits::way
    };
    osmium::apply(reader, locHandler, collector);
    reader.close();
    return collector.ways;
}

std::vector<LoadedWay> splitAtSharedNodes(const std::vector<LoadedWay>& ways) {
    std::unordered_map<std::int64_t, std::size_t> refCounts;
    for (const LoadedWay& way : ways) {
        for (const std::int64_t id : way.nodeIds) {
            ++refCounts[id];
        }
    }

    std::vector<LoadedWay> edges;
    edges.reserve(ways.size());

    for (const LoadedWay& way : ways) {
        const std::size_t count = std::min(way.nodeIds.size(), way.points.size());
        if (count < 2) continue;

        std::size_t segStart = 0;
        for (std::size_t idx = 1; idx != count; ++idx) {
            const bool isLast = (idx + 1 == count);
            const bool isJunction = (refCounts[way.nodeIds[idx]] >= 2);
            if (!isLast && !isJunction) continue;

            LoadedWay part{};
            part.wayId = way.wayId;
            part.highway = way.highway;
            const std::size_t spanLen = idx - segStart + 1;
            part.nodeIds.reserve(spanLen);
            part.points.reserve(spanLen);
            for (std::size_t k = segStart; k <= idx; ++k) {
                part.nodeIds.push_back(way.nodeIds[k]);
                part.points.push_back(way.points[k]);
            }
            if (part.points.size() >= 2) {
                edges.push_back(std::move(part));
            }
            segStart = idx;
        }
    }
    return edges;
}

} // namespace io::osm
