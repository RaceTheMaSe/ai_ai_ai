#pragma once
#include <memory>
#include <optional>
#include <string>
#include <variant>

#include <geom/point.hpp>
#include <units/quantity.hpp>

namespace geo {

struct GeographicCoords {
    units::Latitude lat = units::origin::latitude + 0.0 * mp_units::angular::degree;
    units::Longitude lon = units::origin::longitude + 0.0 * mp_units::angular::degree;
    units::Elevation z = units::origin::elevation + 0.0 * mp_units::si::metre;
};

struct MetricCoords {
    units::East x = units::origin::east + 0.0 * mp_units::si::metre;
    units::North y = units::origin::north + 0.0 * mp_units::si::metre;
    units::Elevation z = units::origin::elevation + 0.0 * mp_units::si::metre;
};

using CoordPayload = std::variant<GeographicCoords, MetricCoords>;

class SpatialReference final {
public:
    static std::shared_ptr<const SpatialReference> create(std::string definition);
    static std::shared_ptr<const SpatialReference> wgs84();
    static std::shared_ptr<const SpatialReference> createLocalTangentPlane(
        const GeographicCoords& anchor);

    ~SpatialReference();
    SpatialReference(const SpatialReference&) = delete;
    SpatialReference& operator=(const SpatialReference&) = delete;

    const std::string& definition() const noexcept { return definition_; }
    bool isGeographic() const noexcept { return geographic_; }
    bool isProjected() const noexcept { return !geographic_; }
    bool isEquivalentTo(const SpatialReference& other) const noexcept;

    CoordPayload transformCoords(
        const CoordPayload& coords,
        const SpatialReference& target) const;

private:
    struct Impl;
    SpatialReference(std::string definition, bool geographic, std::unique_ptr<Impl> impl);

    std::string definition_;
    bool geographic_ = false;
    std::unique_ptr<Impl> impl_;
};

class GeoPoint {
public:
    GeoPoint() = default;
    GeoPoint(std::shared_ptr<const SpatialReference> srs, GeographicCoords coords);
    GeoPoint(std::shared_ptr<const SpatialReference> srs, MetricCoords coords);

    bool valid() const noexcept { return srs_ != nullptr; }
    const std::shared_ptr<const SpatialReference>& srs() const noexcept { return srs_; }
    const CoordPayload& coords() const noexcept { return coords_; }

    GeoPoint transform(const std::shared_ptr<const SpatialReference>& target) const;

    std::optional<geom::Point3> toLocalPoint3() const noexcept;
    std::optional<geom::Point2> toLocalPoint2() const noexcept;

private:
    std::shared_ptr<const SpatialReference> srs_;
    CoordPayload coords_{MetricCoords{}};
};

class GeoExtent {
public:
    GeoExtent() = default;
    GeoExtent(
        std::shared_ptr<const SpatialReference> srs,
        GeographicCoords minCorner,
        GeographicCoords maxCorner);
    GeoExtent(
        std::shared_ptr<const SpatialReference> srs,
        MetricCoords minCorner,
        MetricCoords maxCorner);

    bool valid() const noexcept;
    const std::shared_ptr<const SpatialReference>& srs() const noexcept { return srs_; }
    const CoordPayload& minCorner() const noexcept { return min_; }
    const CoordPayload& maxCorner() const noexcept { return max_; }

    GeoExtent transform(const std::shared_ptr<const SpatialReference>& target) const;
    std::optional<GeoPoint> centroid() const;

private:
    std::shared_ptr<const SpatialReference> srs_;
    CoordPayload min_{MetricCoords{}};
    CoordPayload max_{MetricCoords{}};
};

} // namespace geo
