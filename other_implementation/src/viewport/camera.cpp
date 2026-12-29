#include <viewport/camera.hpp>

#include <algorithm>
#include <cmath>
#include <optional>
#include <mp-units/math.h>

namespace viewport {
namespace {

using mp_units::one;
using mp_units::angular::radian;
using mp_units::si::metre;

struct CameraAxes {
    geom::Point3 eye{};
    geom::Direction3 right = geom::Direction3::fromBasisAxes(1.0, 0.0, 0.0);
    geom::Direction3 up    = geom::Direction3::fromBasisAxes(0.0, 1.0, 0.0);
    geom::Direction3 back  = geom::Direction3::fromBasisAxes(0.0, 0.0, 1.0);
};

CameraAxes buildAxes(const Camera& cam) {
    const geom::Direction3 right =
        cam.orientation.apply(geom::Direction3::fromBasisAxes(1.0, 0.0, 0.0));
    const geom::Direction3 up =
        cam.orientation.apply(geom::Direction3::fromBasisAxes(0.0, 1.0, 0.0));
    const geom::Direction3 back =
        cam.orientation.apply(geom::Direction3::fromBasisAxes(0.0, 0.0, 1.0));
    return CameraAxes{cam.target + cam.distance * back, right, up, back};
}

units::Length dot(geom::Vector3<units::Length> v, geom::Direction3 d) {
    return v.x * d.x() + v.y * d.y() + v.z * d.z();
}

} // namespace

Ray3 Camera::rayAt(NormalizedScreenPoint ndc) const {
    const CameraAxes axes = buildAxes(*this);
    const geom::Direction3 forward = geom::Direction3::fromBasisAxes(
        -axes.back.x(), -axes.back.y(), -axes.back.z());

    if (orthoHalfHeight > 0.0 * metre) {
        const units::Length halfW = aspectRatio * orthoHalfHeight;
        const geom::Point3 origin =
            axes.eye + (ndc.x * halfW) * axes.right + (ndc.y * orthoHalfHeight) * axes.up;
        return Ray3{origin, forward};
    }

    const double tanHalfFov = std::tan(0.5 * (verticalFov / radian).numerical_value_in(one));
    const double sx = ndc.x * aspectRatio * tanHalfFov;
    const double sy = ndc.y * tanHalfFov;
    const geom::Direction3 dir = geom::Direction3::fromBasisAxes(
        forward.x() + sx * axes.right.x() + sy * axes.up.x(),
        forward.y() + sx * axes.right.y() + sy * axes.up.y(),
        forward.z() + sx * axes.right.z() + sy * axes.up.z());
    return Ray3{axes.eye, dir};
}

std::optional<NormalizedScreenPoint> Camera::project(geom::Point3 world) const {
    const CameraAxes axes = buildAxes(*this);
    const geom::Vector3<units::Length> rel = world - axes.eye;
    const units::Length cx = dot(rel, axes.right);
    const units::Length cy = dot(rel, axes.up);
    const units::Length depth = -dot(rel, axes.back);

    if (depth <= 1e-4 * metre) return std::nullopt;

    if (orthoHalfHeight > 0.0 * metre) {
        const units::Length halfW = aspectRatio * orthoHalfHeight;
        if (halfW <= 1e-6 * metre) return std::nullopt;
        return NormalizedScreenPoint{
            (cx / halfW).numerical_value_in(one),
            (cy / orthoHalfHeight).numerical_value_in(one)
        };
    }

    const double tanHalfFov = std::tan(0.5 * (verticalFov / radian).numerical_value_in(one));
    const units::Length halfH = depth * tanHalfFov;
    const units::Length halfW = halfH * aspectRatio;
    if (halfH <= 1e-6 * metre || halfW <= 1e-6 * metre) return std::nullopt;

    return NormalizedScreenPoint{
        (cx / halfW).numerical_value_in(one),
        (cy / halfH).numerical_value_in(one)
    };
}

units::Length Camera::worldTolerance(
    double pixels,
    double viewportHeightPixels,
    geom::Point3 reference) const
{
    const double safeH = std::max(1.0, viewportHeightPixels);
    if (orthoHalfHeight > 0.0 * metre) {
        return (2.0 * pixels / safeH) * orthoHalfHeight;
    }

    const CameraAxes axes = buildAxes(*this);
    const units::Length depth = std::max(1.0 * metre, -dot(reference - axes.eye, axes.back));
    const double tanHalfFov = std::tan(0.5 * (verticalFov / radian).numerical_value_in(one));
    return (2.0 * pixels / safeH) * (depth * tanHalfFov);
}

std::optional<geom::Point3> intersectHorizontalPlane(
    const Ray3& ray,
    units::Elevation planeZ)
{
    const double dz = ray.direction.z();
    if (std::abs(dz) < 1e-6) return std::nullopt;

    const units::Length t = (planeZ - ray.origin.elevation) / dz;
    if (t < 0.0 * metre) return std::nullopt;
    return ray.origin + t * ray.direction;
}

} // namespace viewport
