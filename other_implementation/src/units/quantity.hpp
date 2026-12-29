#pragma once
#include <mp-units/framework.h>
#include <mp-units/systems/angular.h>
#include <mp-units/systems/isq.h>
#include <mp-units/systems/si.h>

namespace units {

using namespace mp_units;

namespace spec {

inline constexpr struct curvature final :
    quantity_spec<curvature, angular::angle / isq::length> {} curvature;
inline constexpr struct curvature_rate final :
    quantity_spec<curvature_rate, curvature / isq::length> {} curvature_rate;
inline constexpr struct slope final :
    quantity_spec<slope, dimensionless> {} slope;
inline constexpr struct cross_slope final :
    quantity_spec<cross_slope, dimensionless> {} cross_slope;

} // namespace spec

namespace origin {

inline constexpr struct east final : absolute_point_origin<isq::length> {} east;
inline constexpr struct north final : absolute_point_origin<isq::length> {} north;
inline constexpr struct elevation final : absolute_point_origin<isq::length> {} elevation;
inline constexpr struct station final : absolute_point_origin<isq::length> {} station;
inline constexpr struct heading final : absolute_point_origin<angular::angle> {} heading;
inline constexpr struct latitude final : absolute_point_origin<angular::angle> {} latitude;
inline constexpr struct longitude final : absolute_point_origin<angular::angle> {} longitude;

} // namespace origin

using Length        = quantity<si::metre, double>;
using Angle         = quantity<angular::radian, double>;
using GeoAngle      = quantity<angular::degree, double>;
using Curvature     = quantity<angular::radian / si::metre, double>;
using CurvatureRate = quantity<angular::radian / (si::metre * si::metre), double>;
using Slope         = quantity<one, double>;
using CrossSlope    = quantity<one, double>;

using East      = quantity_point<si::metre, origin::east, double>;
using North     = quantity_point<si::metre, origin::north, double>;
using Elevation = quantity_point<si::metre, origin::elevation, double>;
using Station   = quantity_point<si::metre, origin::station, double>;
using Heading   = quantity_point<angular::radian, origin::heading, double>;
using Latitude  = quantity_point<angular::degree, origin::latitude, double>;
using Longitude = quantity_point<angular::degree, origin::longitude, double>;

} // namespace units
