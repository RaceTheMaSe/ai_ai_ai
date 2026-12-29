#pragma once

#include "world/core/registry.hpp"
#include "world/core/units.hpp"

namespace world::alignment
{

using namespace world::units;
using world::registry::Setting;

// Decoupled vertical grade-break bead riding along arc length.
// Approximation: single symmetric parabola spanning [pvi_arc - half, pvi_arc + half].
struct HillBead
{
    Setting<Length> pvi_arc{
        150.0 * metre, 150.0 * metre, 0.0 * metre, 2000.0 * metre,
        "vertical", "pvi_arc", "Arc position of the vertical grade-break bead"};
    Setting<Length> pvi_elev{
        8.0 * metre, 8.0 * metre, -50.0 * metre, 200.0 * metre,
        "vertical", "pvi_elev", "Elevation of the vertical grade-break bead"};
    Setting<Length> curve_len{
        80.0 * metre, 80.0 * metre, 10.0 * metre, 600.0 * metre,
        "vertical", "curve_len", "Symmetric parabolic vertical curve length"};
    Setting<Grade> entry_grade{
        0.03 * mpu::one, 0.03 * mpu::one, -0.10 * mpu::one, 0.10 * mpu::one,
        "vertical", "entry_grade", "Incoming longitudinal slope (rise / run)"};
    Setting<Grade> exit_grade{
        -0.02 * mpu::one, -0.02 * mpu::one, -0.10 * mpu::one, 0.10 * mpu::one,
        "vertical", "exit_grade", "Outgoing longitudinal slope (rise / run)"};
};

[[nodiscard]] constexpr Length eval_hill_z(
    const HillBead& bead,
    Length          arc_pos) noexcept
{
    const Length half      = 0.5 * bead.curve_len();
    const Length start_arc = bead.pvi_arc() - half;
    const Length end_arc   = bead.pvi_arc() + half;
    const Length start_z   = bead.pvi_elev() - bead.entry_grade() * half;

    if (arc_pos <= start_arc)
    {
        return start_z + bead.entry_grade() * (arc_pos - start_arc);
    }
    if (arc_pos >= end_arc)
    {
        const Length end_z = bead.pvi_elev() + bead.exit_grade() * half;
        return end_z + bead.exit_grade() * (arc_pos - end_arc);
    }
    const Length u  = arc_pos - start_arc;
    const Grade  dg = bead.exit_grade() - bead.entry_grade();
    return start_z + bead.entry_grade() * u + 0.5 * (dg / bead.curve_len()) * u * u;
}

} // namespace world::alignment
