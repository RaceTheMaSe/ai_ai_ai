#pragma once
#include <geom/direction.hpp>
#include <geom/point.hpp>

namespace geom {

struct Frame2 {
    Point2 origin{};
    Direction2 tangent = Direction2::fromHeading(units::Heading{});
    Direction2 left = tangent.rotatedLeftQuarterTurn();
};

struct Frame3 {
    Point3 origin{};
    Direction3 tangent = Direction3::fromBasisAxes(1.0, 0.0, 0.0);
    Direction3 left = Direction3::fromBasisAxes(0.0, 1.0, 0.0);
    Direction3 up = Direction3::fromBasisAxes(0.0, 0.0, 1.0);
};

} // namespace geom
