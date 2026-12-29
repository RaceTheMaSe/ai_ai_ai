#pragma once

#include <mp-units/math.h>
#include <mp-units/systems/angular.h>
#include <mp-units/systems/angular/math.h>
#include <mp-units/systems/isq.h>
#include <mp-units/systems/si.h>

namespace world::units
{

namespace mpu = mp_units;
using mpu::angular::cos;
using mpu::angular::radian;
using mpu::angular::sin;
using mpu::angular::tan;
using mpu::angular::atan2;
using mpu::si::metre;

using Length                              = mpu::quantity<mpu::isq::length[metre], double>;
using Area                                = mpu::quantity<mpu::isq::area[metre * metre], double>;
using Angle                               = mpu::quantity<mpu::angular::angle[radian], double>;
using Dimensionless                       = mpu::quantity<mpu::one, double>;
inline constexpr auto curvature_unit      = radian / metre;
inline constexpr auto curvature_rate_unit = radian / (metre * metre);

using Curvature                           = mpu::quantity<curvature_unit, double>;
using CurvatureRate                       = mpu::quantity<curvature_rate_unit, double>;
using Grade                               = Dimensionless;
using mpu::si::kilogram;
using mpu::si::pascal;
using mpu::si::second;

using Duration    = mpu::quantity<mpu::isq::duration[second], double>;
using Speed       = mpu::quantity<mpu::isq::speed[metre / second], double>;
using Pressure    = mpu::quantity<mpu::isq::pressure[pascal], double>;
using SurfaceMass = mpu::quantity<kilogram / (metre * metre), double>;

} // namespace world::units
