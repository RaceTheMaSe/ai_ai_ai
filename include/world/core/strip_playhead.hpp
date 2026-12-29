#pragma once

#include "world/core/hill_bead.hpp"
#include "world/core/plan_view.hpp"

namespace world::tool
{

using namespace world::units;
using namespace world::alignment;

struct StripReadout
{
    Length    arc_pos{};
    Length    profile_elev{};
    Curvature plan_curvature{};
};

// UI-agnostic playhead keeping longitudinal profile and curvature strips in lockstep.
struct SharedPlayhead
{
    Length cursor_arc{0.0 * metre};

    constexpr void scrub_to(Length candidate, Length total_len) noexcept
    {
        const Length zero_len{0.0 * metre};
        cursor_arc = candidate < zero_len ? zero_len : (candidate > total_len ? total_len : candidate);
    }

    [[nodiscard]] constexpr StripReadout sample(
        const SingleAlignment& bend,
        const HillBead&   hill) const noexcept
    {
        const AlignmentSample plan = sample_bend(bend, cursor_arc);
        return {cursor_arc, eval_hill_z(hill, cursor_arc), plan.curvature};
    }
};

} // namespace world::tool
