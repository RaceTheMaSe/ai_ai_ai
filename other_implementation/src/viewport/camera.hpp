#pragma once
#include <optional>
#include <geom/direction.hpp>
#include <geom/point.hpp>
#include <geom/rotation.hpp>
#include <units/quantity.hpp>

namespace viewport {

struct NormalizedScreenPoint {
    double x = 0.0;
    double y = 0.0;
};

struct Ray3 {
    geom::Point3 origin{};
    geom::Direction3 direction = geom::Direction3::fromBasisAxes(0.0, 0.0, -1.0);
};

struct Camera {
    geom::Point3 target{};
    geom::Rotation3 orientation = geom::Rotation3::identity();
    units::Length distance{};
    units::Length orthoHalfHeight{};
    units::Angle verticalFov{};
    double aspectRatio = 16.0 / 9.0;

    Ray3 rayAt(NormalizedScreenPoint ndc) const;
    std::optional<NormalizedScreenPoint> project(geom::Point3 world) const;
    units::Length worldTolerance(
        double pixels,
        double viewportHeightPixels,
        geom::Point3 reference) const;
};

std::optional<geom::Point3> intersectHorizontalPlane(
    const Ray3& ray,
    units::Elevation planeZ);

} // namespace viewport
