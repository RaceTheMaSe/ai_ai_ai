#pragma once

#include "world/core/registry.hpp"
#include "world/core/units.hpp"

namespace world::surface
{

using namespace world::units;
using world::registry::Constant;
using world::registry::Setting;

inline constexpr Constant<Length> contour_interval{
    0.10 * metre, "render", "drainage_contour_interval",
    "Metric contour step (10 cm) shown while dragging elevation or cross-slope"};
inline constexpr Constant<Dimensionless> pore_infiltration_share{
    0.5 * mpu::one, "surface", "pore_infiltration_share",
    "Approximation: fraction of surface film entering available void depth per step"};

// Closed 5-setting surface preset (no extra ad-hoc weather/wear multipliers).
struct SurfacePreset
{
    Setting<Length> macro_texture_depth{
        0.0012 * metre, 0.0012 * metre, 0.0002 * metre, 0.0060 * metre,
        "surface", "macro_texture_depth", "Aggregate texture depth bridging thin water films"};
    Setting<Dimensionless> dry_peak_adhesion{
        1.05 * mpu::one, 1.05 * mpu::one, 0.40 * mpu::one, 1.40 * mpu::one,
        "surface", "dry_peak_adhesion", "Baseline dry rubber-to-surface friction ratio"};
    Setting<Length> void_storage_depth{
        0.0 * metre, 0.0 * metre, 0.0 * metre, 0.025 * metre,
        "surface", "void_storage_depth", "Internal pore water depth (0 for dense asphalt)"};
    Setting<Pressure> yield_bearing_pressure{
        1.0e9 * pascal, 1.0e9 * pascal, 2.0e4 * pascal, 1.0e9 * pascal,
        "surface", "yield_bearing_pressure", "Bearing threshold before plastic rutting"};
    Setting<Dimensionless> thermal_inertia{
        1.0 * mpu::one, 1.0 * mpu::one, 0.25 * mpu::one, 2.50 * mpu::one,
        "surface", "thermal_inertia", "Relative thermal buffering against air temperature swings"};
};

// Closed 4-state live cell record inside the sliding surface window.
struct SurfaceCellState
{
    Length      surface_liquid{0.0 * metre};
    Length      stored_subsurface{0.0 * metre};
    SurfaceMass loose_cover{0.0 * (kilogram / (metre * metre))};
    Length      plastic_offset{0.0 * metre};
};

[[nodiscard]] constexpr SurfacePreset make_dense_asphalt_preset() noexcept
{
    return SurfacePreset{};
}

[[nodiscard]] constexpr SurfacePreset make_soft_turf_preset() noexcept
{
    SurfacePreset p{};
    p.macro_texture_depth.default_val    = 0.0050 * metre;
    p.dry_peak_adhesion.default_val      = 0.62 * mpu::one;
    p.void_storage_depth.default_val     = 0.018 * metre;
    p.yield_bearing_pressure.default_val = 1.2e5 * pascal;
    p.thermal_inertia.default_val        = 0.85 * mpu::one;
    p.macro_texture_depth.reset();
    p.dry_peak_adhesion.reset();
    p.void_storage_depth.reset();
    p.yield_bearing_pressure.reset();
    p.thermal_inertia.reset();
    return p;
}

// Approximation: lumped single-cell rainfall capture, void absorption, and
// slope-proportional film outflow over step `dt`.
constexpr void step_surface_cell(
    SurfaceCellState&    cell,
    const SurfacePreset& preset,
    Speed                rainfall_rate,
    Dimensionless        slope_magnitude,
    Length               cell_span,
    Duration             dt) noexcept
{
    const Length zero_len{0.0 * metre};
    cell.surface_liquid    = cell.surface_liquid + rainfall_rate * dt;

    const Length free_void = preset.void_storage_depth() - cell.stored_subsurface;
    if (free_void > zero_len && cell.surface_liquid > zero_len)
    {
        const Length absorbed  = cell.surface_liquid * pore_infiltration_share();
        const Length delta     = absorbed < free_void ? absorbed : free_void;
        cell.stored_subsurface = cell.stored_subsurface + delta;
        cell.surface_liquid    = cell.surface_liquid - delta;
    }

    const Dimensionless drain_frac = slope_magnitude * ((rainfall_rate * dt) / cell_span);
    const Dimensionless clamped    = drain_frac < Dimensionless{0.9 * mpu::one} ? drain_frac : Dimensionless{0.9 * mpu::one};
    cell.surface_liquid            = cell.surface_liquid * (1.0 * mpu::one - clamped);
}

// Approximation: quasi-static excess pressure sinkage (zero on rigid pavement).
constexpr void stamp_wheel_load(
    SurfaceCellState&    cell,
    const SurfacePreset& preset,
    Pressure             contact_pressure,
    Length               sink_scale) noexcept
{
    const Pressure excess = contact_pressure - preset.yield_bearing_pressure();
    if (excess <= Pressure{0.0 * pascal})
    {
        return;
    }
    const Dimensionless ratio = excess / preset.yield_bearing_pressure();
    cell.plastic_offset       = cell.plastic_offset - sink_scale * ratio;
}

} // namespace world::surface
