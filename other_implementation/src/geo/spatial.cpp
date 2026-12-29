#include <proj.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <geo/spatial.hpp>
#include <iomanip>
#include <locale>
#include <memory>
#include <mutex>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <variant>

namespace geo
{
namespace
{

using mp_units::one;
using mp_units::angular::degree;
using mp_units::si::metre;

double rawLatDeg(units::Latitude v) noexcept
{
    return (v.quantity_from(units::origin::latitude) / (1.0 * degree)).numerical_value_in(one);
}

double rawLonDeg(units::Longitude v) noexcept
{
    return (v.quantity_from(units::origin::longitude) / (1.0 * degree)).numerical_value_in(one);
}

double rawEastM(units::East v) noexcept
{
    return (v.quantity_from(units::origin::east) / (1.0 * metre)).numerical_value_in(one);
}

double rawNorthM(units::North v) noexcept
{
    return (v.quantity_from(units::origin::north) / (1.0 * metre)).numerical_value_in(one);
}

double rawElevM(units::Elevation v) noexcept
{
    return (v.quantity_from(units::origin::elevation) / (1.0 * metre)).numerical_value_in(one);
}

bool isGeographicProjType(PJ_TYPE type) noexcept
{
    switch (type)
    {
        case PJ_TYPE_GEOGRAPHIC_CRS:
        case PJ_TYPE_GEOGRAPHIC_2D_CRS:
        case PJ_TYPE_GEOGRAPHIC_3D_CRS:
            return true;
        default:
            return false;
    }
}

} // namespace

struct SpatialReference::Impl
{
    PJ_CONTEXT*                                  ctx = nullptr;
    mutable std::mutex                           mutex;
    mutable std::unordered_map<std::string, PJ*> pipelineCache;

    ~Impl()
    {
        for (auto& entry : pipelineCache)
        {
            if (entry.second != nullptr)
            {
                proj_destroy(entry.second);
            }
        }
        if (ctx != nullptr)
        {
            proj_context_destroy(ctx);
        }
    }

    PJ* pipelineTo(const std::string& srcDef, const std::string& dstDef) const
    {
        std::lock_guard<std::mutex> lock(mutex);
        const auto                  found = pipelineCache.find(dstDef);
        if (found != pipelineCache.end())
        {
            return found->second;
        }

        PJ* raw = proj_create_crs_to_crs(ctx, srcDef.c_str(), dstDef.c_str(), nullptr);
        if (raw == nullptr)
        {
            const int err = proj_context_errno(ctx);
            throw std::runtime_error(
                std::string("PROJ failed to create transform: ") + proj_context_errno_string(ctx, err));
        }

        PJ* normalized = proj_normalize_for_visualization(ctx, raw);
        proj_destroy(raw);
        if (normalized == nullptr)
        {
            const int err = proj_context_errno(ctx);
            throw std::runtime_error(
                std::string("PROJ failed to normalize axis order: ") + proj_context_errno_string(ctx, err));
        }

        pipelineCache.emplace(dstDef, normalized);
        return normalized;
    }
};

SpatialReference::SpatialReference(
    std::string           definition,
    bool                  geographic,
    std::unique_ptr<Impl> impl) : definition_(std::move(definition)),
                                  geographic_(geographic),
                                  impl_(std::move(impl)) {}

SpatialReference::~SpatialReference() = default;

std::shared_ptr<const SpatialReference> SpatialReference::create(std::string definition)
{
    auto impl = std::make_unique<Impl>();
    impl->ctx = proj_context_create();
    if (impl->ctx == nullptr)
    {
        throw std::runtime_error("Failed to create PROJ context");
    }

    PJ* probe = proj_create(impl->ctx, definition.c_str());
    if (probe == nullptr)
    {
        const int err = proj_context_errno(impl->ctx);
        throw std::runtime_error(
            "Invalid PROJ definition (" + definition + "): " + proj_context_errno_string(impl->ctx, err));
    }

    const PJ_TYPE projType = proj_get_type(probe);
    const bool    isGeo    = isGeographicProjType(projType);
    proj_destroy(probe);

    return std::shared_ptr<const SpatialReference>(
        new SpatialReference(std::move(definition), isGeo, std::move(impl)));
}

std::shared_ptr<const SpatialReference> SpatialReference::wgs84()
{
    static const std::shared_ptr<const SpatialReference> kWgs84 = create("EPSG:4326");
    return kWgs84;
}


std::shared_ptr<const SpatialReference> SpatialReference::createLocalTangentPlane(
    const GeographicCoords& anchor)
{
    std::ostringstream oss;
    oss.imbue(std::locale::classic());
    oss << std::setprecision(12)
        << "PROJCRS[\"Local Tangent Plane\","
        << "BASEGEOGCRS[\"WGS 84\","
        << "DATUM[\"World Geodetic System 1984\","
        << "ELLIPSOID[\"WGS 84\",6378137,298.257223563,"
        << "LENGTHUNIT[\"metre\",1]]],"
        << "PRIMEM[\"Greenwich\",0,ANGLEUNIT[\"degree\",0.0174532925199433]]],"
        << "CONVERSION[\"Topocentric\","
        << "METHOD[\"Geographic/topocentric conversions\",ID[\"EPSG\",9837]],"
        << "PARAMETER[\"Latitude of topocentric origin\"," << rawLatDeg(anchor.lat)
        << ",ANGLEUNIT[\"degree\",0.0174532925199433],ID[\"EPSG\",8834]],"
        << "PARAMETER[\"Longitude of topocentric origin\"," << rawLonDeg(anchor.lon)
        << ",ANGLEUNIT[\"degree\",0.0174532925199433],ID[\"EPSG\",8835]],"
        << "PARAMETER[\"Ellipsoidal height of topocentric origin\"," << rawElevM(anchor.z)
        << ",LENGTHUNIT[\"metre\",1],ID[\"EPSG\",8836]]],"
        << "CS[Cartesian,3],"
        << "AXIS[\"topocentric East (U)\",east,ORDER[1],LENGTHUNIT[\"metre\",1]],"
        << "AXIS[\"topocentric North (V)\",north,ORDER[2],LENGTHUNIT[\"metre\",1]],"
        << "AXIS[\"topocentric height (W)\",up,ORDER[3],LENGTHUNIT[\"metre\",1]]]";
    return create(oss.str());
}

bool SpatialReference::isEquivalentTo(const SpatialReference& other) const noexcept
{
    return (this == &other) || (definition_ == other.definition_);
}

CoordPayload SpatialReference::transformCoords(
    const CoordPayload&     coords,
    const SpatialReference& target) const
{
    if (isEquivalentTo(target))
    {
        return coords;
    }

    PJ_COORD inCoord{};
    if (const auto* geoIn = std::get_if<GeographicCoords>(&coords))
    {
        inCoord = proj_coord(rawLonDeg(geoIn->lon), rawLatDeg(geoIn->lat), rawElevM(geoIn->z), 0.0);
    }
    else
    {
        const auto& metIn = std::get<MetricCoords>(coords);
        inCoord           = proj_coord(rawEastM(metIn.x), rawNorthM(metIn.y), rawElevM(metIn.z), 0.0);
    }

    PJ* pj = impl_->pipelineTo(definition_, target.definition_);
    proj_errno_reset(pj);
    const PJ_COORD outCoord = proj_trans(pj, PJ_FWD, inCoord);
    const int      err      = proj_errno(pj);
    if (err != 0)
    {
        throw std::runtime_error(
            std::string("PROJ transform failed: ") + proj_context_errno_string(impl_->ctx, err));
    }

    if (target.isGeographic())
    {
        return GeographicCoords{
            units::origin::latitude + outCoord.lpz.phi * degree,
            units::origin::longitude + outCoord.lpz.lam * degree,
            units::origin::elevation + outCoord.lpz.z * metre};
    }

    return MetricCoords{
        units::origin::east + outCoord.enu.e * metre,
        units::origin::north + outCoord.enu.n * metre,
        units::origin::elevation + outCoord.enu.u * metre};
}

GeoPoint::GeoPoint(std::shared_ptr<const SpatialReference> srs, GeographicCoords coords) : srs_(std::move(srs)), coords_(coords)
{
    if (!srs_ || !srs_->isGeographic())
    {
        throw std::invalid_argument("GeographicCoords require a geographic SpatialReference");
    }
}

GeoPoint::GeoPoint(std::shared_ptr<const SpatialReference> srs, MetricCoords coords) : srs_(std::move(srs)), coords_(coords)
{
    if (!srs_ || !srs_->isProjected())
    {
        throw std::invalid_argument("MetricCoords require a projected or local SpatialReference");
    }
}

GeoPoint GeoPoint::transform(const std::shared_ptr<const SpatialReference>& target) const
{
    if (!valid() || !target)
    {
        throw std::invalid_argument("Cannot transform invalid GeoPoint or null target SRS");
    }
    const CoordPayload next = srs_->transformCoords(coords_, *target);
    if (target->isGeographic())
    {
        return GeoPoint(target, std::get<GeographicCoords>(next));
    }
    return GeoPoint(target, std::get<MetricCoords>(next));
}

std::optional<geom::Point3> GeoPoint::toLocalPoint3() const noexcept
{
    const auto* met = std::get_if<MetricCoords>(&coords_);
    if (met == nullptr)
    {
        return std::nullopt;
    }
    return geom::Point3{met->x, met->y, met->z};
}

std::optional<geom::Point2> GeoPoint::toLocalPoint2() const noexcept
{
    const auto* met = std::get_if<MetricCoords>(&coords_);
    if (met == nullptr)
    {
        return std::nullopt;
    }
    return geom::Point2{met->x, met->y};
}

GeoExtent::GeoExtent(
    std::shared_ptr<const SpatialReference> srs,
    GeographicCoords                        minCorner,
    GeographicCoords                        maxCorner) : srs_(std::move(srs)),
                                  min_(minCorner),
                                  max_(maxCorner)
{
    if (!srs_ || !srs_->isGeographic())
    {
        throw std::invalid_argument("GeographicCoords require a geographic SpatialReference");
    }
}

GeoExtent::GeoExtent(
    std::shared_ptr<const SpatialReference> srs,
    MetricCoords                            minCorner,
    MetricCoords                            maxCorner) : srs_(std::move(srs)),
                              min_(minCorner),
                              max_(maxCorner)
{
    if (!srs_ || !srs_->isProjected())
    {
        throw std::invalid_argument("MetricCoords require a projected or local SpatialReference");
    }
}

bool GeoExtent::valid() const noexcept
{
    if (!srs_)
    {
        return false;
    }
    if (const auto* geoMin = std::get_if<GeographicCoords>(&min_))
    {
        const auto& geoMax = std::get<GeographicCoords>(max_);
        return geoMin->lat <= geoMax.lat && geoMin->lon <= geoMax.lon && geoMin->z <= geoMax.z;
    }
    const auto& metMin = std::get<MetricCoords>(min_);
    const auto& metMax = std::get<MetricCoords>(max_);
    return metMin.x <= metMax.x && metMin.y <= metMax.y && metMin.z <= metMax.z;
}

GeoExtent GeoExtent::transform(const std::shared_ptr<const SpatialReference>& target) const
{
    if (!valid() || !target)
    {
        return GeoExtent{};
    }
    if (srs_->isEquivalentTo(*target))
    {
        return *this;
    }

    std::array<GeoPoint, 4> corners{};
    if (const auto* geoMin = std::get_if<GeographicCoords>(&min_))
    {
        const auto& geoMax = std::get<GeographicCoords>(max_);
        corners            = {
            GeoPoint(srs_, GeographicCoords{geoMin->lat, geoMin->lon, geoMin->z}).transform(target),
            GeoPoint(srs_, GeographicCoords{geoMin->lat, geoMax.lon, geoMin->z}).transform(target),
            GeoPoint(srs_, GeographicCoords{geoMax.lat, geoMax.lon, geoMax.z}).transform(target),
            GeoPoint(srs_, GeographicCoords{geoMax.lat, geoMin->lon, geoMax.z}).transform(target)};
    }
    else
    {
        const auto& metMin = std::get<MetricCoords>(min_);
        const auto& metMax = std::get<MetricCoords>(max_);
        corners            = {
            GeoPoint(srs_, MetricCoords{metMin.x, metMin.y, metMin.z}).transform(target),
            GeoPoint(srs_, MetricCoords{metMax.x, metMin.y, metMin.z}).transform(target),
            GeoPoint(srs_, MetricCoords{metMax.x, metMax.y, metMax.z}).transform(target),
            GeoPoint(srs_, MetricCoords{metMin.x, metMax.y, metMax.z}).transform(target)};
    }

    if (target->isGeographic())
    {
        GeographicCoords accMin = std::get<GeographicCoords>(corners[0].coords());
        GeographicCoords accMax = accMin;
        for (std::size_t idx = 1; idx != corners.size(); ++idx)
        {
            const auto& corner = std::get<GeographicCoords>(corners[idx].coords());
            accMin.lat         = std::min(accMin.lat, corner.lat);
            accMin.lon         = std::min(accMin.lon, corner.lon);
            accMin.z           = std::min(accMin.z, corner.z);
            accMax.lat         = std::max(accMax.lat, corner.lat);
            accMax.lon         = std::max(accMax.lon, corner.lon);
            accMax.z           = std::max(accMax.z, corner.z);
        }
        return GeoExtent(target, accMin, accMax);
    }

    MetricCoords accMin = std::get<MetricCoords>(corners[0].coords());
    MetricCoords accMax = accMin;
    for (std::size_t idx = 1; idx != corners.size(); ++idx)
    {
        const auto& corner = std::get<MetricCoords>(corners[idx].coords());
        accMin.x           = std::min(accMin.x, corner.x);
        accMin.y           = std::min(accMin.y, corner.y);
        accMin.z           = std::min(accMin.z, corner.z);
        accMax.x           = std::max(accMax.x, corner.x);
        accMax.y           = std::max(accMax.y, corner.y);
        accMax.z           = std::max(accMax.z, corner.z);
    }
    return GeoExtent(target, accMin, accMax);
}

std::optional<GeoPoint> GeoExtent::centroid() const
{
    if (!valid())
    {
        return std::nullopt;
    }
    if (const auto* geoMin = std::get_if<GeographicCoords>(&min_))
    {
        const auto& geoMax = std::get<GeographicCoords>(max_);
        return GeoPoint(srs_, GeographicCoords{geoMin->lat + 0.5 * (geoMax.lat - geoMin->lat), geoMin->lon + 0.5 * (geoMax.lon - geoMin->lon), geoMin->z + 0.5 * (geoMax.z - geoMin->z)});
    }
    const auto& metMin = std::get<MetricCoords>(min_);
    const auto& metMax = std::get<MetricCoords>(max_);
    return GeoPoint(srs_, MetricCoords{metMin.x + 0.5 * (metMax.x - metMin.x), metMin.y + 0.5 * (metMax.y - metMin.y), metMin.z + 0.5 * (metMax.z - metMin.z)});
}

} // namespace geo
