#pragma once

namespace geom {

template <typename Quantity>
struct Vector2 {
    Quantity x{};
    Quantity y{};
};

template <typename Quantity>
struct Vector3 {
    Quantity x{};
    Quantity y{};
    Quantity z{};
};

template <typename Quantity>
constexpr Vector2<Quantity> operator*(double scalar, Vector2<Quantity> v) noexcept {
    return Vector2<Quantity>{scalar * v.x, scalar * v.y};
}

template <typename Quantity>
constexpr Vector3<Quantity> operator*(double scalar, Vector3<Quantity> v) noexcept {
    return Vector3<Quantity>{scalar * v.x, scalar * v.y, scalar * v.z};
}

} // namespace geom
