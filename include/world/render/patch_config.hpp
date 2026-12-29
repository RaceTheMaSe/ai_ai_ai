#pragma once

#include "world/core/registry.hpp"

namespace world::render {

using namespace world::units;
using world::registry::Setting;

struct PatchConfig {
    Setting<Length> span{
        500.0 * metre, 500.0 * metre, 100.0 * metre, 2000.0 * metre,
        "render", "patch_span", "Side length of the square v0.1 local ground patch"
    };
    Setting<Length> cell_step{
        2.0 * metre, 2.0 * metre, 0.5 * metre, 10.0 * metre,
        "render", "patch_cell_step", "Grid sample spacing across the local ground patch"
    };
    Setting<Length> peak_height{
        18.0 * metre, 18.0 * metre, 0.0 * metre, 120.0 * metre,
        "render", "patch_peak_height", "Placeholder hill height for Milestone 1 visual check"
    };
    Setting<Length> near_plane{
        0.25 * metre, 0.25 * metre, 0.05 * metre, 2.0 * metre,
        "render", "base_near_plane", "Reversed-Z near clip distance at ground level"
    };
};

} // namespace world::render

