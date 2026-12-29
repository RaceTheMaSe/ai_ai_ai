#pragma once

#include "world/core/alignment_config.hpp"
#include "world/core/hill_bead.hpp"
#include "world/core/registry.hpp"
#include "world/core/surface_model.hpp"

#include <array>

namespace world::drive
{

using namespace world::units;
using namespace world::alignment;
using namespace world::surface;
using world::registry::Constant;
using world::registry::Setting;

inline constexpr Constant<Dimensionless> water_drag_coeff{
    1.5 * mpu::one, "drive", "water_drag_coeff",
    "Approximation: hydrodynamic drag sensitivity to film-to-texture fill ratio"};
inline constexpr Constant<Dimensionless> turf_rolling_drag{
    0.08 * mpu::one, "drive", "turf_rolling_drag",
    "Approximation: extra rolling drag coefficient on deformable turf verge"};

struct TestRigConfig
{
    Setting<Length> half_track{
        0.80 * metre, 0.80 * metre, 0.60 * metre, 1.10 * metre,
        "drive", "half_track", "Half lateral distance between left and right wheel centers"};
    Setting<Length> half_wheelbase{
        1.35 * metre, 1.35 * metre, 1.00 * metre, 2.20 * metre,
        "drive", "half_wheelbase", "Half longitudinal distance between front and rear axles"};
    Setting<Pressure> tire_pressure{
        2.4e5 * pascal, 2.4e5 * pascal, 1.5e5 * pascal, 8.5e5 * pascal,
        "drive", "tire_pressure", "Nominal contact patch pressure for verge sinkage"};
    Setting<Length> sink_scale{
        0.015 * metre, 0.015 * metre, 0.002 * metre, 0.050 * metre,
        "drive", "sink_scale", "Approximation: vertical sinkage per unit yield excess ratio"};
};

struct WheelContact
{
    bool          on_turf{false};
    Length        height{};
    Dimensionless drag{};
};

struct ChassisFeedback
{
    std::array<WheelContact, 4> wheels{};          // FL, FR, RL, RR (+y left, -y right)
    Grade                       roll_slope{};      // Positive tilts right side lower than left
    Dimensionless               right_pull_bias{}; // Positive drags right side harder than left
};

// Approximation: quasi-static 4-corner cross-section sample without suspension dynamics.
[[nodiscard]] constexpr ChassisFeedback sample_chassis_pass(
    const AlignmentConfig&       bend_cfg,
    const HillBead&         hill,
    const TestRigConfig&    rig,
    const SurfacePreset&    asphalt,
    const SurfacePreset&    turf,
    const SurfaceCellState& left_cell,
    const SurfaceCellState& right_cell,
    Length                  arc_pos,
    Length                  lane_center_y) noexcept
{
    const Length base_z     = eval_hill_z(hill, arc_pos);
    const Length hw         = bend_cfg.half_lane_width();
    const Length crown_drop = ral_normal_crown() * hw;

    const std::array<Length, 4> wheel_arc{
        arc_pos + rig.half_wheelbase(), arc_pos + rig.half_wheelbase(),
        arc_pos - rig.half_wheelbase(), arc_pos - rig.half_wheelbase()};
    const std::array<Length, 4> wheel_y{
        lane_center_y + rig.half_track(), lane_center_y - rig.half_track(),
        lane_center_y + rig.half_track(), lane_center_y - rig.half_track()};
    ChassisFeedback out{};
    for (std::size_t i = 0; i < 4u; ++i)
    {
        const Length         abs_y   = mpu::abs(wheel_y[i]);
        const bool           is_left = (i == 0u || i == 2u);
        SurfaceCellState     cell    = is_left ? left_cell : right_cell;
        const bool           on_turf = abs_y > hw;
        const SurfacePreset& mat     = on_turf ? turf : asphalt;
        stamp_wheel_load(cell, mat, rig.tire_pressure(), rig.sink_scale());

        const Length        z_arc      = eval_hill_z(hill, wheel_arc[i]);
        const Length        drop       = on_turf ? (crown_drop + ral_verge_fall() * (abs_y - hw)) : (ral_normal_crown() * abs_y);
        const Dimensionless film_ratio = cell.surface_liquid / mat.macro_texture_depth();
        const Dimensionless extra_drag =
            (on_turf ? turf_rolling_drag() : Dimensionless{0.0 * mpu::one}) + water_drag_coeff() * film_ratio;

        out.wheels[i] = {on_turf, (z_arc - base_z) + base_z - drop + cell.plastic_offset, extra_drag};
    }

    const Length left_z  = 0.5 * (out.wheels[0].height + out.wheels[2].height);
    const Length right_z = 0.5 * (out.wheels[1].height + out.wheels[3].height);
    out.roll_slope       = (left_z - right_z) / (2.0 * rig.half_track());
    out.right_pull_bias =
        0.5 * (out.wheels[1].drag + out.wheels[3].drag) - 0.5 * (out.wheels[0].drag + out.wheels[2].drag);
    return out;
}

} // namespace world::drive
