#pragma once

#include "world/core/alignment_draft.hpp"
#include "world/editor/events.hpp"
#include "world/render/pick_ray.hpp"
#include <functional>
#include <optional>

namespace world::editor {

using namespace world::units;
using namespace world::math;
using namespace world::alignment;
using namespace world::render;

class Tool {
public:
    virtual ~Tool() = default;
    [[nodiscard]] virtual bool is_dragging() const noexcept = 0;
    [[nodiscard]] virtual bool on_press(
        const PointerEvent& ev,
        const LocalCamera& cam
    ) = 0;
    virtual void on_move(
        const PointerEvent& ev,
        const LocalCamera& cam
    ) = 0;
    virtual void on_release(const PointerEvent& ev) = 0;
    virtual bool on_cancel() = 0;
};
[[nodiscard]] constexpr std::optional<Position<LocalTangentFrame>>
raycast_work_plane(
    const PointerEvent& ev,
    const LocalCamera& cam,
    Length plane_z
) noexcept {
    if (ev.view_w_px <= 0.0 || ev.view_h_px <= 0.0) {
        return std::nullopt;
    }
    const Dimensionless ndc_x{((2.0 * ev.x_px / ev.view_w_px) - 1.0) * mpu::one};
    const Dimensionless ndc_y{(1.0 - (2.0 * ev.y_px / ev.view_h_px)) * mpu::one};
    return intersect_horizontal_plane(
        ray_from_camera(cam, ndc_x, ndc_y), plane_z
    );
}
class AlignmentTool final : public Tool {
public:
    AlignmentDraftSession& draft;
    Length work_plane_z{0.0 * metre};
    Length pick_radius{45.0 * metre};
    std::function<void()> on_scene_changed{};

    explicit AlignmentTool(AlignmentDraftSession& session) noexcept
        : draft(session) {}

    [[nodiscard]] bool is_dragging() const noexcept override {
        return draft.dragging;
    }

    [[nodiscard]] bool on_press(
        const PointerEvent& ev,
        const LocalCamera& cam
    ) override {
        if (ev.button == PointerButton::Right && draft.dragging) {
            return on_cancel();
        }
        if (ev.button != PointerButton::Left) {
            return false;
        }
        const auto hit = raycast_work_plane(ev, cam, work_plane_z);
        if (!hit.has_value()) {
            return false;
        }
        const Length dx = hit->x - draft.valid_plan.intersection.x;
        const Length dy = hit->y - draft.valid_plan.intersection.y;
        if (mpu::hypot(dx, dy) > pick_radius) {
            return false;
        }
        draft.begin_drag();
        return true;
    }

    void on_move(
        const PointerEvent& ev,
        const LocalCamera& cam
    ) override {
        if (!draft.dragging) {
            return;
        }
        if (const auto hit = raycast_work_plane(ev, cam, work_plane_z)) {
            draft.drag_intersection(*hit);
            if (on_scene_changed) {
                on_scene_changed();
            }
        }
    }

    void on_release(const PointerEvent& ev) override {
        if (ev.button != PointerButton::Left || !draft.dragging) {
            return;
        }
        if (draft.commit() && on_scene_changed) {
            on_scene_changed();
        }
    }

    bool on_cancel() override {
        if (!draft.dragging) {
            return false;
        }
        draft.cancel();
        if (on_scene_changed) {
            on_scene_changed();
        }
        return true;
    }
};

} // namespace world::editor
