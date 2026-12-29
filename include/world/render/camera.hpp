#pragma once

#include "world/core/linear_algebra.hpp"

#include <array>
#include <numbers>

namespace world::render
{

using namespace world::units;
using namespace world::math;

struct LocalCamera
{
    Position<LocalTangentFrame>  pos{0.0 * metre, -180.0 * metre, 45.0 * metre};
    Direction<LocalTangentFrame> right{1.0 * mpu::one, 0.0 * mpu::one, 0.0 * mpu::one};
    Direction<LocalTangentFrame> forward{0.0 * mpu::one, 1.0 * mpu::one, 0.0 * mpu::one};
    Direction<LocalTangentFrame> up{0.0 * mpu::one, 0.0 * mpu::one, 1.0 * mpu::one};
    Angle                        vertical_fov{(55.0 * std::numbers::pi / 180.0) * radian};
    Dimensionless                aspect{(16.0 / 9.0) * mpu::one};
};

struct GpuMat4
{
    std::array<float, 16> m{};
};

// Infinite Reversed-Z right-handed perspective ([0, 1] depth clip: near -> 1.0, inf -> 0.0).
[[nodiscard]] constexpr GpuMat4 reversed_z_infinite_perspective(
    Angle         vertical_fov,
    Dimensionless aspect,
    Length        near_plane) noexcept
{
    const Dimensionless f = (1.0 * mpu::one) / tan(0.5 * vertical_fov);
    GpuMat4             out{};
    out.m[0]  = static_cast<float>((f / aspect).numerical_value_in(mpu::one));
    out.m[5]  = static_cast<float>(f.numerical_value_in(mpu::one));
    out.m[11] = -1.0f;
    out.m[14] = static_cast<float>(near_plane.numerical_value_in(metre));
    return out;
}

[[nodiscard]] constexpr std::array<float, 3> camera_relative_f32(
    const Position<LocalTangentFrame>& world_pt,
    const LocalCamera&                 cam) noexcept
{
    const Displacement<LocalTangentFrame> d = world_pt - cam.pos;
    return {
        static_cast<float>(dot(d, cam.right).numerical_value_in(metre)),
        static_cast<float>(dot(d, cam.up).numerical_value_in(metre)),
        static_cast<float>((-dot(d, cam.forward)).numerical_value_in(metre))};
}

} // namespace world::render
