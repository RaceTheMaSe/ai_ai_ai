#pragma once
#include <geom/direction.hpp>
#include <geom/vector.hpp>
#include <units/quantity.hpp>

namespace geom {

class Rotation2 {
public:
    explicit Rotation2(units::Angle delta) noexcept : delta_(delta) {}
    units::Angle angle() const noexcept { return delta_; }

    Direction2 apply(Direction2 d) const noexcept;
    template <typename Quantity>
    Vector2<Quantity> apply(Vector2<Quantity> v) const noexcept;

private:
    units::Angle delta_{};
};

class Rotation3 {
public:
    static Rotation3 identity() noexcept { return Rotation3{}; }
    static Rotation3 fromAxisAngle(Direction3 axis, units::Angle angle) noexcept;

    Rotation3 inverse() const noexcept;
    Rotation3 operator*(Rotation3 rhs) const noexcept;

    Direction3 apply(Direction3 d) const noexcept;
    template <typename Quantity>
    Vector3<Quantity> apply(Vector3<Quantity> v) const noexcept;

private:
    double w_ = 1.0;
    double x_ = 0.0;
    double y_ = 0.0;
    double z_ = 0.0;
};

} // namespace geom
