#pragma once

#include "units.hpp"

#include <concepts>

namespace world::math
{

using namespace world::units;

template <typename F>
concept CoordinateFrame = requires { typename F::frame_tag; };

struct LocalTangentFrame
{
    using frame_tag = LocalTangentFrame;
}; // x East, y North, z Up

template <CoordinateFrame Frame>
struct Displacement
{
    Length x{};
    Length y{};
    Length z{};
};

template <CoordinateFrame Frame>
struct Direction
{
    Dimensionless x{};
    Dimensionless y{};
    Dimensionless z{};
};

template <CoordinateFrame Frame>
struct Position
{
    Length x{};
    Length y{};
    Length z{};
};

template <CoordinateFrame Frame>
[[nodiscard]] constexpr Displacement<Frame> operator-(
    const Position<Frame>& a,
    const Position<Frame>& b) noexcept
{
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}

template <CoordinateFrame Frame>
[[nodiscard]] constexpr Length dot(
    const Displacement<Frame>& a,
    const Direction<Frame>&    b) noexcept
{
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

template <CoordinateFrame Frame>
[[nodiscard]] constexpr Direction<Frame> normalize(
    const Displacement<Frame>& v) noexcept
{
    const Area   len2 = v.x * v.x + v.y * v.y + v.z * v.z;
    const Length len  = mpu::sqrt(len2);
    return {v.x / len, v.y / len, v.z / len};
}

template <CoordinateFrame Frame>
[[nodiscard]] constexpr Position<Frame> operator+(
    const Position<Frame>&     p,
    const Displacement<Frame>& d) noexcept
{
    return {p.x + d.x, p.y + d.y, p.z + d.z};
}

template <CoordinateFrame Frame>
[[nodiscard]] constexpr Displacement<Frame> operator*(
    const Direction<Frame>& dir,
    Length                  len) noexcept
{
    return {dir.x * len, dir.y * len, dir.z * len};
}

} // namespace world::math
