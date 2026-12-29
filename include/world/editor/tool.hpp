#pragma once

#include "world/core/alignment_draft.hpp"
#include "world/core/alignment_project.hpp"
#include "world/editor/events.hpp"
#include "world/editor/intersection_context.hpp"

#include <cstdint>
#include <functional>

namespace world::editor
{

using namespace world::units;
using namespace world::math;
using namespace world::alignment;
using namespace world::render;

class Tool
{
public:
    virtual ~Tool()                                         = default;
    [[nodiscard]] virtual bool is_dragging() const noexcept = 0;
    [[nodiscard]] virtual bool on_press(
        PointerButton              button,
        const IntersectionContext& ctx)                  = 0;
    virtual void on_move(const IntersectionContext& ctx) = 0;
    virtual void on_release(PointerButton button)        = 0;
    virtual bool on_cancel()                             = 0;
};

class AlignmentTool final : public Tool
{
public:
    AlignmentDraftSession& draft;
    SelectionSet&          selection;
    std::uint32_t          alignment_id{1u};
    Length                 pick_radius{45.0 * metre};
    std::function<void()>  on_scene_changed{};

    AlignmentTool(
        AlignmentDraftSession& session,
        SelectionSet&          sel,
        std::uint32_t          id = 1u) noexcept
        : draft(session),
          selection(sel),
          alignment_id(id) {}

    [[nodiscard]] bool is_dragging() const noexcept override
    {
        return draft.dragging;
    }

    [[nodiscard]] bool on_press(
        PointerButton              button,
        const IntersectionContext& ctx) override
    {
        if (button == PointerButton::Right && draft.dragging)
        {
            return on_cancel();
        }
        if (button != PointerButton::Left || !ctx.work_plane_hit.has_value())
        {
            return false;
        }
        const Length         dx                = ctx.work_plane_hit->x - draft.valid_plan.intersection.x;
        const Length         dy                = ctx.work_plane_hit->y - draft.valid_plan.intersection.y;
        const bool           near_intersection = mpu::hypot(dx, dy) <= pick_radius;
        const PlanProjection on_curve          = project_onto_plan(
            draft.valid_plan, ctx.work_plane_hit->x, ctx.work_plane_hit->y);
        if (!near_intersection && on_curve.distance > pick_radius)
        {
            return false;
        }
        selection.active = AlignmentIntersectionTarget{alignment_id};
        draft.begin_drag();
        return true;
    }

    // include/world/editor/tool.hpp (inside AlignmentTool::on_move)
    void on_move(const IntersectionContext& ctx) override
    {
        if (!draft.dragging || !ctx.work_plane_hit.has_value())
        {
            return;
        }
        draft.drag_intersection(*ctx.work_plane_hit);
    }

    void on_release(PointerButton button) override
    {
        if (button != PointerButton::Left || !draft.dragging)
        {
            return;
        }
        if (draft.commit() && on_scene_changed)
        {
            on_scene_changed();
        }
    }

    bool on_cancel() override
    {
        if (!draft.dragging)
        {
            return false;
        }
        draft.cancel();
        if (on_scene_changed)
        {
            on_scene_changed();
        }
        return true;
    }
};

} // namespace world::editor
