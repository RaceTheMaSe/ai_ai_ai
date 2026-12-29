#pragma once

#include "world/core/surface_model.hpp"

#include <cmath>

namespace world::render
{

using namespace world::units;
using world::surface::SurfaceCellState;
using world::surface::SurfacePreset;
using world::surface::contour_interval;

// Approximation: linear film-to-texture fill ratio maps wet sheen onto.
[[nodiscard]] constexpr Dimensionless wet_sheen_factor(
    const SurfaceCellState& cell,
    const SurfacePreset&    preset) noexcept
{
    const Dimensionless ratio = cell.surface_liquid / preset.macro_texture_depth();
    const Dimensionless zero_d{0.0 * mpu::one};
    const Dimensionless one_d{1.0 * mpu::one};
    return ratio < zero_d ? zero_d : (ratio > one_d ? one_d : ratio);
}

// Whisper-quiet 10 cm contour line mask visible only while dragging elevation/slope.
[[nodiscard]] inline Dimensionless drag_contour_mask(
    Length elev,
    bool   is_dragging,
    Length line_half_width) noexcept
{
    const Dimensionless zero_d{0.0 * mpu::one};
    const Dimensionless one_d{1.0 * mpu::one};
    if (!is_dragging)
    {
        return zero_d;
    }
    const double        step  = contour_interval().numerical_value_in(metre);
    const double        z     = elev.numerical_value_in(metre);
    const Length        dist  = std::abs(std::remainder(z, step)) * metre;
    const Dimensionless phase = dist / line_half_width;
    return phase <= one_d ? (one_d - phase) : zero_d;
}

} // namespace world::render
