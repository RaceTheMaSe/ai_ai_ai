#pragma once
#include <curve2d/element.hpp>
#include <geom/frame.hpp>
#include <geom/point.hpp>
#include <units/quantity.hpp>
#include <utility>

namespace curve2d
{

struct Bounds
{
    geom::Point2 min{};
    geom::Point2 max{};

    units::Length lowerBoundDistance(geom::Point2 query) const noexcept;
};

struct Sample
{
    units::Station       station{};
    geom::Frame2         frame{};
    units::Heading       heading{};
    units::Curvature     curvature{};
    units::CurvatureRate curvatureRate{};
};

struct Element
{
    units::Station       start{};
    units::Length        length{};
    geom::Point2         origin{};
    units::Heading       startHeading{};
    units::Curvature     startCurvature{};
    units::CurvatureRate curvatureRate{};

    Sample evaluate(units::Length local) const;
    Bounds bounds(units::Length margin) const;
};

inline std::pair<Element, Element> splitElement(const Element& el, units::Length u)
{
    const Sample        mid      = el.evaluate(u);
    const units::Length firstLen = mid.station - el.start;
    const Element       first{
        el.start,
        firstLen,
        el.origin,
        el.startHeading,
        el.startCurvature,
        el.curvatureRate};
    const Element second{
        mid.station,
        el.length - firstLen,
        mid.frame.origin,
        mid.heading,
        mid.curvature,
        el.curvatureRate};
    return {first, second};
}

} // namespace curve2d
