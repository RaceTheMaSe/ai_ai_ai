#pragma once

#include "world/core/linear_algebra.hpp"
#include "world/core/registry.hpp"
#include <numbers>

namespace world::render {

using namespace world::units;
using namespace world::math;
using world::registry::Setting;

inline constexpr double deg_to_rad = std::numbers::pi / 180.0;

struct LightingConfig {
    Setting<Angle> sun_elevation{
        (12.0 * deg_to_rad) * radian, (12.0 * deg_to_rad) * radian,
        (2.0 * deg_to_rad) * radian, (85.0 * deg_to_rad) * radian,
        "render", "sun_elevation", "Solar altitude above local East-North horizon"
    };
    Setting<Angle> sun_azimuth{
        (115.0 * deg_to_rad) * radian, (115.0 * deg_to_rad) * radian,
        (-180.0 * deg_to_rad) * radian, (180.0 * deg_to_rad) * radian,
        "render", "sun_azimuth", "Solar bearing counterclockwise from East (+x)"
    };
    Setting<Dimensionless> direct_weight{
        1.0 * mpu::one, 1.0 * mpu::one, 0.0 * mpu::one, 1.0 * mpu::one,
        "render", "direct_weight", "Share of directional sunlight versus diffuse sky fill"
    };
    Setting<Dimensionless> sky_fill{
        0.25 * mpu::one, 0.25 * mpu::one, 0.05 * mpu::one, 1.0 * mpu::one,
        "render", "sky_fill", "Diffuse sky hemisphere irradiance relative to unit sun"
    };
};

[[nodiscard]] constexpr LightingConfig make_raking_sun_preset() noexcept {
    return LightingConfig{};
}

[[nodiscard]] constexpr LightingConfig make_overcast_preset() noexcept {
    LightingConfig cfg{};
    cfg.sun_elevation.default_val = (55.0 * deg_to_rad) * radian;
    cfg.direct_weight.default_val = 0.08 * mpu::one;
    cfg.sky_fill.default_val = 0.92 * mpu::one;
    cfg.sun_elevation.reset();
    cfg.direct_weight.reset();
    cfg.sky_fill.reset();
    return cfg;
}
[[nodiscard]] constexpr Direction<LocalTangentFrame> sun_direction(
    const LightingConfig& cfg
) noexcept {
    const Dimensionless cos_el = cos(cfg.sun_elevation());
    return {
        cos_el * cos(cfg.sun_azimuth()),
        cos_el * sin(cfg.sun_azimuth()),
        sin(cfg.sun_elevation())
    };
}


} // namespace world::render

