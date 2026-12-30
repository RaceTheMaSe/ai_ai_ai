#include <mp-units/math.h>

#include <algorithm>
#include <cmath>
#include <geom/direction.hpp>
#include <geom/rotation.hpp>
#include <numbers>
#include <render/camera_rig.hpp>

namespace render
{
namespace
{

using mp_units::angular::degree;
using mp_units::angular::radian;
using mp_units::si::metre;

constexpr double kMinPitchRad      = 0.08;
constexpr double kMaxPitchRad      = 0.5 * std::numbers::pi - 0.02;
constexpr double kOrbitSensitivity = 0.006;

bool hasButton(std::uint8_t mask, PointerButton button) noexcept
{
    return (mask & static_cast<std::uint8_t>(button)) != 0;
}

viewport::NormalizedScreenPoint toNdc(
    double              xPx,
    double              yPx,
    const ViewportSize& size) noexcept
{
    const double w = std::max(1.0, size.widthPx);
    const double h = std::max(1.0, size.heightPx);
    return viewport::NormalizedScreenPoint{
        (2.0 * xPx / w) - 1.0,
        1.0 - (2.0 * yPx / h)};
}

} // namespace

CameraRig::CameraRig()
{
    camera_.target = geom::Point3{
        units::origin::east + 0.0 * metre,
        units::origin::north + 0.0 * metre,
        units::origin::elevation + 0.0 * metre};
    camera_.distance        = 500.0 * metre;
    camera_.orthoHalfHeight = 150.0 * metre;
    camera_.verticalFov     = 45.0 * degree;
    syncCameraPose();
}

void CameraRig::setViewMode(ViewMode mode) noexcept
{
    if (mode_ == mode) return;
    mode_ = mode;
    syncCameraPose();
}

void CameraRig::setViewportSize(ViewportSize size) noexcept
{
    size_.widthPx       = std::max(1.0, size.widthPx);
    size_.heightPx      = std::max(1.0, size.heightPx);
    camera_.aspectRatio = size_.widthPx / size_.heightPx;
}

void CameraRig::onPointerDrag(const PointerInput& input) noexcept
{
    const bool rightHeld  = hasButton(input.buttons, PointerButton::Right);
    const bool middleHeld = hasButton(input.buttons, PointerButton::Middle);

    if (mode_ == ViewMode::Orbit3D && rightHeld && !input.shiftHeld)
    {
        yawRad_ = std::remainder(
            yawRad_ - input.dxPx * kOrbitSensitivity,
            2.0 * std::numbers::pi);
        pitchRad_ = std::clamp(
            pitchRad_ + input.dyPx * kOrbitSensitivity,
            kMinPitchRad,
            kMaxPitchRad);
        syncCameraPose();
        return;
    }

    if (!rightHeld && !middleHeld)
    {
        return;
    }

    // Derive horizontal pan axes straight from camera_.orientation so drag direction
    // always tracks screen right / screen up regardless of yaw or tilt.
    const auto screenRight = camera_.orientation.apply(
        geom::Direction3::fromBasisAxes(1.0, 0.0, 0.0));
    const auto screenUp = camera_.orientation.apply(
        geom::Direction3::fromBasisAxes(0.0, 1.0, 0.0));

    double       rx   = screenRight.x();
    double       ry   = screenRight.y();
    const double rLen = std::hypot(rx, ry);
    if (rLen > 1e-6)
    {
        rx /= rLen;
        ry /= rLen;
    }
    else
    {
        rx = 1.0;
        ry = 0.0;
    }

    double       fx   = screenUp.x();
    double       fy   = screenUp.y();
    const double fLen = std::hypot(fx, fy);
    if (fLen > 1e-6)
    {
        fx /= fLen;
        fy /= fLen;
    }
    else
    {
        fx = -ry;
        fy = rx;
    }

    const units::Length scale =
        camera_.worldTolerance(1.0, size_.heightPx, camera_.target);
    const double rightStep = -input.dxPx;
    const double upStep    = input.dyPx;

    camera_.target         = camera_.target + geom::Vector3<units::Length>{(rx * rightStep + fx * upStep) * scale, (ry * rightStep + fy * upStep) * scale, 0.0 * metre};
    syncCameraPose();
}

void CameraRig::onWheel(double deltaSteps) noexcept
{
    if (std::abs(deltaSteps) <= 1e-9) return;
    const double factor = std::pow(0.88, deltaSteps);
    camera_.orthoHalfHeight =
        std::clamp(camera_.orthoHalfHeight * factor, 5.0 * metre, 10000.0 * metre);
    camera_.distance =
        std::clamp(camera_.distance * factor, 10.0 * metre, 20000.0 * metre);
    syncCameraPose();
}

void CameraRig::focusOn(geom::Point3 target, units::Length span) noexcept
{
    camera_.target              = target;
    const units::Length clamped = std::clamp(span, 10.0 * metre, 10000.0 * metre);
    camera_.orthoHalfHeight     = 0.5 * clamped;
    camera_.distance            = 1.6 * clamped;
    syncCameraPose();
}

std::optional<geom::Point2> CameraRig::pickWorkPlane(
    double                       xPx,
    double                       yPx,
    units::Elevation             planeZ,
    std::optional<units::Length> maxTargetDistance) const noexcept
{
    const viewport::Ray3 ray = camera_.rayAt(toNdc(xPx, yPx, size_));
    const auto           hit = viewport::intersectHorizontalPlane(ray, planeZ);
    if (!hit)
    {
        return std::nullopt;
    }

    const std::optional<units::Length> safeLimit = maxTargetDistance ? maxTargetDistance : ((mode_ == ViewMode::Orbit3D) ? std::optional<units::Length>{5.0 * camera_.distance} : std::nullopt);
    if (safeLimit)
    {
        const units::Length distFromTarget = mp_units::hypot(
            hit->east - camera_.target.east,
            hit->north - camera_.target.north);
        if (distFromTarget > *safeLimit)
        {
            return std::nullopt;
        }
    }

    return geom::Point2{hit->east, hit->north};
}

void CameraRig::syncCameraPose() noexcept
{
    if (mode_ == ViewMode::Plan2D)
    {
        // Keep top-down plan view strictly north-up so prior Orbit3D yaw never leaks in.
        yawRad_             = 0.0;
        camera_.orientation = geom::Rotation3::identity();
        return;
    }
    const auto   upAxis    = geom::Direction3::fromBasisAxes(0.0, 0.0, 1.0);
    const auto   rightAxis = geom::Direction3::fromBasisAxes(1.0, 0.0, 0.0);
    const auto   yawRot    = geom::Rotation3::fromAxisAngle(upAxis, yawRad_ * radian);
    const double tiltRad   = 0.5 * std::numbers::pi - pitchRad_;
    const auto   tiltRot   = geom::Rotation3::fromAxisAngle(rightAxis, tiltRad * radian);
    camera_.orientation    = yawRot * tiltRot;
}

} // namespace render
