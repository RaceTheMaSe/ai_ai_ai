#pragma once

#include "world/core/hill_bead.hpp"
#include "world/core/plan_view.hpp"
#include "world/editor/intersection_context.hpp"
#include "world/editor/span_drag.hpp"
#include "world/editor/tool.hpp"

#include <cstdint>
#include <functional>

namespace world::editor
{

using namespace world::units;
using namespace world::math;
using namespace world::alignment;
using namespace world::render;
using world::alignment::HillBead;

class VerticalBeadTool final : public Tool
{
public:
    const PlanView&       plan;
    HillBead&             bead;
    SelectionSet&         selection;
    SpanDragHelper        elevation_drag{};
    std::uint32_t         alignment_id{1u};
    Length                pick_radius{30.0 * metre};
    std::function<void()> on_scene_changed{};

    VerticalBeadTool(
        const PlanView& active_plan,
        HillBead&       target_bead,
        SelectionSet&   sel,
        std::uint32_t   id = 1u) noexcept
        : plan(active_plan),
          bead(target_bead),
          selection(sel),
          alignment_id(id) {}

    [[nodiscard]] bool is_dragging() const noexcept override
    {
        return elevation_drag.active;
    }

    [[nodiscard]] bool on_press(
        PointerButton              button,
        const IntersectionContext& ctx) override
    {
        if (button == PointerButton::Right && elevation_drag.active)
        {
            return on_cancel();
        }
        if (button != PointerButton::Left)
        {
            return false;
        }
        const PlanSample anchor = sample_plan_view(plan, bead.pvi_arc());
        const auto       hit_z  = intersect_vertical_line(ctx.ray, anchor.pos.x, anchor.pos.y);
        if (!hit_z.has_value())
        {
            return false;
        }
        if (mpu::abs(*hit_z - bead.pvi_elev()) > pick_radius)
        {
            return false;
        }
        selection.active = VerticalIntersectionTarget{alignment_id};
        elevation_drag.begin(
            bead.pvi_elev(), bead.pvi_elev.min_val, bead.pvi_elev.max_val);
        return true;
    }
// include/world/editor/vertical_bead_tool.hpp (inside VerticalBeadTool::on_move)
    void on_move(const IntersectionContext& ctx) override {
        if (!elevation_drag.active) {
            return;
        }
        const PlanSample anchor = sample_plan_view(plan, bead.pvi_arc());
        const auto hit_z = intersect_vertical_line(ctx.ray, anchor.pos.x, anchor.pos.y);
        if (!hit_z.has_value()) {
            return;
        }
        bead.pvi_elev.set(elevation_drag.update(*hit_z, ctx.mods.alt));
    }

    void on_release(PointerButton button) override
    {
        if (button != PointerButton::Left || !elevation_drag.active)
        {
            return;
        }
        bead.pvi_elev.set(elevation_drag.commit());
        if (on_scene_changed)
        {
            on_scene_changed();
        }
    }

    bool on_cancel() override
    {
        if (!elevation_drag.active)
        {
            return false;
        }
        bead.pvi_elev.set(elevation_drag.cancel());
        if (on_scene_changed)
        {
            on_scene_changed();
        }
        return true;
    }
};

} // namespace world::editor
