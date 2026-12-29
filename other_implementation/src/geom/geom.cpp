#include <geom/direction.hpp>
#include <geom/point.hpp>
#include <geom/rotation.hpp>

#include <cmath>
#include <mp-units/math.h>

namespace geom {
namespace {

using mp_units::one;
using mp_units::angular::radian;

} // namespace

Vector2<units::Length> operator-(Point2 a, Point2 b) {
    return Vector2<units::Length>{a.east - b.east, a.north - b.north};
}

Point2 operator+(Point2 p, Vector2<units::Length> offset) {
    return Point2{p.east + offset.x, p.north + offset.y};
}

Vector3<units::Length> operator-(Point3 a, Point3 b) {
    return Vector3<units::Length>{
        a.east - b.east,
        a.north - b.north,
        a.elevation - b.elevation
    };
}

Point3 operator+(Point3 p, Vector3<units::Length> offset) {
    return Point3{
        p.east + offset.x,
        p.north + offset.y,
        p.elevation + offset.z
    };
}

Direction2 Direction2::fromHeading(units::Heading heading) {
    const double theta =
        (heading.quantity_from(units::origin::heading) / radian).numerical_value_in(one);
    return Direction2{std::cos(theta), std::sin(theta)};
}

std::optional<Direction2> Direction2::tryNormalize(
    Vector2<units::Length> v,
    units::Length minLength)
{
    const units::Length len = mp_units::hypot(v.x, v.y);
    if (len < minLength) return std::nullopt;
    return Direction2{
        (v.x / len).numerical_value_in(one),
        (v.y / len).numerical_value_in(one)
    };
}

std::optional<Direction3> Direction3::tryNormalize(
    Vector3<units::Length> v,
    units::Length minLength)
{
    const units::Length len = mp_units::hypot(mp_units::hypot(v.x, v.y), v.z);
    if (len < minLength) return std::nullopt;
    return Direction3{
        (v.x / len).numerical_value_in(one),
        (v.y / len).numerical_value_in(one),
        (v.z / len).numerical_value_in(one)
    };
}

Direction3 Direction3::fromBasisAxes(double x, double y, double z) {
    const double n = std::hypot(std::hypot(x, y), z);
    if (n <= 0.0) return Direction3{0.0, 0.0, 1.0};
    return Direction3{x / n, y / n, z / n};
}

Direction2 Rotation2::apply(Direction2 d) const noexcept {
    const double a = (delta_ / radian).numerical_value_in(one);
    const double c = std::cos(a);
    const double s = std::sin(a);
    return Direction2::fromHeading(
        units::origin::heading +
        std::atan2(s * d.x() + c * d.y(), c * d.x() - s * d.y()) * radian);
}

Rotation3 Rotation3::fromAxisAngle(Direction3 axis, units::Angle angle) noexcept {
    const double half = 0.5 * (angle / radian).numerical_value_in(one);
    const double s = std::sin(half);
    Rotation3 q{};
    q.w_ = std::cos(half);
    q.x_ = axis.x() * s;
    q.y_ = axis.y() * s;
    q.z_ = axis.z() * s;
    return q;
}

Rotation3 Rotation3::inverse() const noexcept {
    Rotation3 q{};
    q.w_ = w_;
    q.x_ = -x_;
    q.y_ = -y_;
    q.z_ = -z_;
    return q;
}

Rotation3 Rotation3::operator*(Rotation3 rhs) const noexcept {
    Rotation3 out{};
    out.w_ = w_ * rhs.w_ - x_ * rhs.x_ - y_ * rhs.y_ - z_ * rhs.z_;
    out.x_ = w_ * rhs.x_ + x_ * rhs.w_ + y_ * rhs.z_ - z_ * rhs.y_;
    out.y_ = w_ * rhs.y_ - x_ * rhs.z_ + y_ * rhs.w_ + z_ * rhs.x_;
    out.z_ = w_ * rhs.z_ + x_ * rhs.y_ - y_ * rhs.x_ + z_ * rhs.w_;
    const double n = std::hypot(std::hypot(out.w_, out.x_), std::hypot(out.y_, out.z_));
    if (n > 0.0) {
        out.w_ /= n;
        out.x_ /= n;
        out.y_ /= n;
        out.z_ /= n;
    }
    return out;
}

Direction3 Rotation3::apply(Direction3 d) const noexcept {
    const double tx = 2.0 * (y_ * d.z() - z_ * d.y());
    const double ty = 2.0 * (z_ * d.x() - x_ * d.z());
    const double tz = 2.0 * (x_ * d.y() - y_ * d.x());
    return Direction3::fromBasisAxes(
        d.x() + w_ * tx + (y_ * tz - z_ * ty),
        d.y() + w_ * ty + (z_ * tx - x_ * tz),
        d.z() + w_ * tz + (x_ * ty - y_ * tx));
}

} // namespace geom
