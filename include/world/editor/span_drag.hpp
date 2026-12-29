#pragma once

#include "world/core/units.hpp"

#include <functional>

namespace world::editor
{

using namespace world::units;

// Optional snap hook (mirrors distancenodesnapprovider): bypass while Alt is held.
using LengthSnapFn = std::function<Length(Length raw_value)>;

// Reusable 1D station/offset drag state shared by vertical_intersection beads
// and SectionStrip width/step handles.
struct SpanDragHelper
{
    bool         active{false};
    Length       start_value{0.0 * metre};
    Length       current_value{0.0 * metre};
    Length       min_value{0.0 * metre};
    Length       max_value{1000.0 * metre};
    LengthSnapFn snap{};

    constexpr void begin(Length initial, Length lo, Length hi) noexcept
    {
        active        = true;
        min_value     = lo;
        max_value     = hi;
        start_value   = clamp_value(initial);
        current_value = start_value;
    }

    [[nodiscard]] Length update(Length candidate, bool bypass_snap)
    {
        if (!active)
        {
            return current_value;
        }
        Length next = clamp_value(candidate);
        if (!bypass_snap && snap)
        {
            next = clamp_value(snap(next));
        }
        current_value = next;
        return current_value;
    }

    [[nodiscard]] constexpr Length cancel() noexcept
    {
        active        = false;
        current_value = start_value;
        return current_value;
    }

    [[nodiscard]] constexpr Length commit() noexcept
    {
        active      = false;
        start_value = current_value;
        return current_value;
    }

private:
    [[nodiscard]] constexpr Length clamp_value(Length v) const noexcept
    {
        return v < min_value ? min_value : (v > max_value ? max_value : v);
    }
};

} // namespace world::editor
