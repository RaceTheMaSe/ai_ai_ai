#pragma once
#include <cstdint>
#include <geom/point.hpp>
#include <units/quantity.hpp>

namespace chain2d {

using VertexId = std::uint64_t;

enum class TransitionMode : std::uint8_t {
    Symmetric,
    Inflection
};

struct Vertex {
    geom::Point2 position{};
    units::Length radius{};
    units::Length parameter{};
    TransitionMode mode = TransitionMode::Symmetric;
    bool locked = false;
    VertexId id = 0;
};

} // namespace chain2d
