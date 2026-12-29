#pragma once
#include <geom/vector.hpp>
#include <units/quantity.hpp>

namespace geom {

struct Point2 {
    units::East east{};
    units::North north{};

    friend Vector2<units::Length> operator-(Point2 a, Point2 b);
    friend Point2 operator+(Point2 p, Vector2<units::Length> offset);
};

struct Point3 {
    units::East east{};
    units::North north{};
    units::Elevation elevation{};

    friend Vector3<units::Length> operator-(Point3 a, Point3 b);
    friend Point3 operator+(Point3 p, Vector3<units::Length> offset);
};

} // namespace geom
