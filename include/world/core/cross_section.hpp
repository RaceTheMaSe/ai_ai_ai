#pragma once

#include "world/core/hill_bead.hpp"
#include "world/core/surface_model.hpp"
#include "world/core/units.hpp"
#include <cstdint>
#include <span>
#include <vector>

namespace world::alignment {

using namespace world::units;
using world::surface::SurfacePreset;

enum class Side : std::uint8_t {
    Left,  // outward along +t (left of reference line)
    Right  // outward along -t (right of reference line)
};

enum class Basis : std::uint8_t {
    Rolled, // rotated by reference-line frame roll (superelevation / banking)
    Level   // anchored to gravity (curbstones, walls, drainage ditches)
};

struct SectionStrip {
    Side side{Side::Left};
    Basis basis{Basis::Rolled};
    Length width{0.0 * metre};
    Length inner_step{0.0 * metre};
    Grade outward_slope{0.0 * mpu::one}; // rise / run outward from inner edge
    SurfacePreset surface{};
};

struct SectionSample {
    Length lateral_t{0.0 * metre};
    Length height_offset{0.0 * metre};
    Grade transverse_slope{0.0 * mpu::one};
    const SurfacePreset* surface{nullptr};
};

// Evaluates one strip at outward local distance eta in [0, strip.width].
// Approximation: linear slope per strip; positive roll tilts +t (Left) downward.
[[nodiscard]] constexpr SectionSample eval_strip_sample(
    const SectionStrip& strip,
    Length eta,
    Angle roll
) noexcept {
    const Length zero_len{0.0 * metre};
    const Length u = eta < zero_len ? zero_len : (eta > strip.width ? strip.width : eta);
    const Length h = strip.inner_step + strip.outward_slope * u;
    const double side_sign = strip.side == Side::Left ? 1.0 : -1.0;

    if (strip.basis == Basis::Level) {
        return {
            side_sign * u,
            h,
            side_sign * strip.outward_slope,
            &strip.surface
        };
    }

    const Angle signed_roll = strip.side == Side::Left ? -roll : roll;
    const Dimensionless c = cos(signed_roll);
    const Dimensionless s = sin(signed_roll);
    const Length dt = u * c - h * s;
    const Length dz = u * s + h * c;
    const Dimensionless denom = c - strip.outward_slope * s;
    const Grade slope = mpu::abs(denom) > Dimensionless{1e-6 * mpu::one}
        ? (s + strip.outward_slope * c) / denom
        : Grade{0.0 * mpu::one};
    return {side_sign * dt, dz, side_sign * slope, &strip.surface};
}

// Marches outward along one side from t = 0, z = 0, chaining each strip onto the
// prior strip's outer edge so Level curbs and ditches meet Rolled lanes seamlessly.
[[nodiscard]] constexpr SectionSample sample_side_strips(
    std::span<const SectionStrip> strips,
    Length abs_t,
    Angle roll
) noexcept {
    const Length zero_len{0.0 * metre};
    Length cursor_t{0.0 * metre};
    Length cursor_z{0.0 * metre};

    for (std::size_t i = 0; i < strips.size(); ++i) {
        const SectionStrip& strip = strips[i];
        const SectionSample outer = eval_strip_sample(strip, strip.width, roll);
        const Length span_t = mpu::abs(outer.lateral_t);
        const bool is_last = (i + 1u == strips.size());

        if (abs_t <= cursor_t + span_t || is_last) {
            const Length rem = abs_t > cursor_t ? (abs_t - cursor_t) : zero_len;
            const Dimensionless frac = span_t > Length{1e-6 * metre}
                ? Dimensionless(rem / span_t)
                : Dimensionless{0.0 * mpu::one};
            const Dimensionless one_d{1.0 * mpu::one};
            const Dimensionless clamped = frac > one_d ? one_d : frac;
            const SectionSample local =
                eval_strip_sample(strip, clamped * strip.width, roll);
            const double sign = strip.side == Side::Left ? 1.0 : -1.0;
            return {
                sign * cursor_t + local.lateral_t,
                cursor_z + local.height_offset,
                local.transverse_slope,
                local.surface
            };
        }
        cursor_t = cursor_t + span_t;
        cursor_z = cursor_z + outer.height_offset;
    }
    return {};
}

} // namespace world::alignment

