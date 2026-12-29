#pragma once

#include "world/core/registry.hpp"

namespace world::alignment {

using namespace world::units;
using world::registry::Constant;
using world::registry::Setting;

inline constexpr Constant<Grade> ral_normal_crown{
    0.025 * mpu::one, "cross_section", "ral_normal_crown",
    "Standard symmetric carriageway cross-fall (RAL 2012)"
};
inline constexpr Constant<Grade> ral_verge_fall{
    0.060 * mpu::one, "cross_section", "ral_verge_fall",
    "Standard outward unpaved Bankett drain slope (RAL 2012)"
};
inline constexpr Constant<Dimensionless> ral_clothoid_a_ratio{
    0.5 * mpu::one, "alignment", "ral_clothoid_a_ratio",
    "Balanced clothoid parameter ratio A / R inside [1/3, 1] (RAL 2012)"
};
struct AlignmentConfig {
    Setting<Length> radius{
        120.0 * metre, 120.0 * metre, 30.0 * metre, 1000.0 * metre,
        "alignment", "arc_radius", "Circular arc radius of the horizontal alignment"
    };
    Setting<Length> half_lane_width{
        3.50 * metre, 3.50 * metre, 2.75 * metre, 4.00 * metre,
        "cross_section", "half_lane_width", "Carriageway half-width on each side"
    };
    Setting<Length> verge_width{
        1.50 * metre, 1.50 * metre, 0.50 * metre, 3.00 * metre,
        "cross_section", "verge_width", "Outer unpaved Bankett width per side"
    };
    Setting<Grade> side_slope{
        (2.0 / 3.0) * mpu::one, (2.0 / 3.0) * mpu::one,
        0.25 * mpu::one, 1.50 * mpu::one,
        "cross_section", "side_slope", "Cut and fill daylight slope ratio (rise / run)"
    };
};

} // namespace world::alignment
