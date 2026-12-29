#pragma once
#include <optional>
#include <geom/vector.hpp>
#include <units/quantity.hpp>

namespace geom {

class Direction2 {
public:
    static Direction2 fromHeading(units::Heading heading);
    static std::optional<Direction2> tryNormalize(
        Vector2<units::Length> v,
        units::Length minLength);

    double x() const noexcept { return x_; }
    double y() const noexcept { return y_; }
    Direction2 rotatedLeftQuarterTurn() const noexcept { return Direction2{-y_, x_}; }

private:
    constexpr Direction2(double x, double y) noexcept : x_(x), y_(y) {}
    double x_;
    double y_;
};

class Direction3 {
public:
    static std::optional<Direction3> tryNormalize(
        Vector3<units::Length> v,
        units::Length minLength);
    static Direction3 fromBasisAxes(double x, double y, double z);

    double x() const noexcept { return x_; }
    double y() const noexcept { return y_; }
    double z() const noexcept { return z_; }

private:
    constexpr Direction3(double x, double y, double z) noexcept : x_(x), y_(y), z_(z) {}
    double x_;
    double y_;
    double z_;
};

template <typename Quantity>
Vector2<Quantity> operator*(Quantity magnitude, Direction2 dir) {
    return Vector2<Quantity>{magnitude * dir.x(), magnitude * dir.y()};
}

template <typename Quantity>
Vector3<Quantity> operator*(Quantity magnitude, Direction3 dir) {
    return Vector3<Quantity>{magnitude * dir.x(), magnitude * dir.y(), magnitude * dir.z()};
}

} // namespace geom
