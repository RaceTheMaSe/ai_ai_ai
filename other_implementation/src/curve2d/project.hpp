#pragma once
#include <cstddef>
#include <optional>
#include <span>
#include <curve2d/element.hpp>

namespace curve2d {

struct Hit {
    std::size_t index = 0;
    units::Station station{};
    units::Length lateral{};
    units::Length distance{};
    bool interior = false;
    Sample sample{};
};

struct Hint {
    std::size_t index = 0;
    units::Length local{};
};

Hit projectTracked(
    std::span<const Element> elements,
    geom::Point2 query,
    Hint& hint,
    units::Length fallbackRadius);

std::optional<Hit> pickNearest(
    std::span<const Element> elements,
    std::span<const Bounds> bounds,
    geom::Point2 query,
    units::Length maxDistance);

} // namespace curve2d
