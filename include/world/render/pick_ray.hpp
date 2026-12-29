#pragma once

#include "world/core/linear_algebra.hpp"
#include "world/render/camera.hpp"

#include <optional>

namespace world::render
{

using namespace world::units;
using namespace world::math;

struct Ray3
{
    Position<LocalTangentFrame>  origin{};
    Direction<LocalTangentFrame> dir{0.0 * mpu::one, 0.0 * mpu::one, -1.0 * mpu::one};
};

// Normalized screen point: x in [-1, 1] left -> right, y in [-1, 1] bottom -> top.
[[nodiscard]] constexpr Ray3 ray_from_camera(
    const LocalCamera& cam,
    Dimensionless      ndc_x,
    Dimensionless      ndc_y) noexcept
{
    const Dimensionless                   tan_half = tan(0.5 * cam.vertical_fov);
    const Dimensionless                   sx       = ndc_x * cam.aspect * tan_half;
    const Dimensionless                   sy       = ndc_y * tan_half;
    const Displacement<LocalTangentFrame> raw{
        (cam.forward.x + sx * cam.right.x + sy * cam.up.x) * metre,
        (cam.forward.y + sx * cam.right.y + sy * cam.up.y) * metre,
        (cam.forward.z + sx * cam.right.z + sy * cam.up.z) * metre};
    return {cam.pos, normalize(raw)};
}

// Intersects `ray` with horizontal plane z = plane_z for dragging `intersection` handles.
[[nodiscard]] constexpr std::optional<Position<LocalTangentFrame>>
intersect_horizontal_plane(
    const Ray3& ray,
    Length      plane_z) noexcept
{
    if (mpu::abs(ray.dir.z) < Dimensionless{1e-6 * mpu::one})
    {
        return std::nullopt;
    }
    const Length travel = (plane_z - ray.origin.z) / ray.dir.z;
    if (travel < Length{0.0 * metre})
    {
        return std::nullopt;
    }
    return ray.origin + ray.dir * travel;
}

// Resolves elevation along the plumb line (anchor_x, anchor_y, z) closest to `ray`
// so dragging a `vertical_intersection` bead never shifts horizontal coordinates.
[[nodiscard]] constexpr std::optional<Length>
intersect_vertical_line(
    const Ray3& ray,
    Length      anchor_x,
    Length      anchor_y) noexcept
{
    const Dimensionless horiz_len2 = ray.dir.x * ray.dir.x + ray.dir.y * ray.dir.y;
    if (horiz_len2 < Dimensionless{1e-6 * mpu::one})
    {
        return std::nullopt; // Top-down view: scrub station along horizontal plane instead
    }
    const Length dx     = anchor_x - ray.origin.x;
    const Length dy     = anchor_y - ray.origin.y;
    const Length travel = (dx * ray.dir.x + dy * ray.dir.y) / horiz_len2;
    if (travel < Length{0.0 * metre})
    {
        return std::nullopt;
    }
    return ray.origin.z + ray.dir.z * travel;
}

} // namespace world::render
