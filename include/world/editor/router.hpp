#pragma once

#include "world/editor/tool.hpp"

#include <cmath>
#include <functional>
#include <utility>
#include <vector>

namespace world::editor
{

struct OrbitCameraController
{
    Position<LocalTangentFrame> target{0.0 * metre, 0.0 * metre, 0.0 * metre};
    Angle                       azimuth{(-1.2) * radian};
    Angle                       elevation{0.45 * radian};
    Length                      radius{240.0 * metre};
    bool                        middle_down{false};
    bool                        move_fwd{false};
    bool                        move_back{false};
    bool                        move_left{false};
    bool                        move_right{false};
    bool                        move_up{false};
    bool                        move_down{false};

    [[nodiscard]] LocalCamera build_camera(Dimensionless aspect) const noexcept
    {
        const Dimensionless                ce  = cos(elevation);
        const Position<LocalTangentFrame>  pos = target + Displacement<LocalTangentFrame>{radius * ce * cos(azimuth), radius * ce * sin(azimuth), radius * sin(elevation)};
        const Direction<LocalTangentFrame> fwd = normalize(target - pos);
        const Direction<LocalTangentFrame> world_up{
            0.0 * mpu::one, 0.0 * mpu::one, 1.0 * mpu::one};
        const Displacement<LocalTangentFrame> raw_right{
            (fwd.y * world_up.z - fwd.z * world_up.y) * metre,
            (fwd.z * world_up.x - fwd.x * world_up.z) * metre,
            (fwd.x * world_up.y - fwd.y * world_up.x) * metre};
        const Direction<LocalTangentFrame> right = normalize(raw_right);
        const Direction<LocalTangentFrame> up{
            right.y * fwd.z - right.z * fwd.y,
            right.z * fwd.x - right.x * fwd.z,
            right.x * fwd.y - right.y * fwd.x};
        LocalCamera cam{};
        cam.pos     = pos;
        cam.right   = right;
        cam.forward = fwd;
        cam.up      = up;
        cam.aspect  = aspect;
        return cam;
    }

    void on_pointer_move(const PointerEvent& ev, Dimensionless aspect) noexcept
    {
        if (!middle_down)
        {
            return;
        }
        if (!ev.mods.shift)
        {
            azimuth             = azimuth - (ev.dx_px * 0.005) * radian;
            const Angle next_el = elevation + (ev.dy_px * 0.005) * radian;
            const Angle min_el{0.06 * radian};
            const Angle max_el{1.50 * radian};
            elevation = next_el < min_el ? min_el : (next_el > max_el ? max_el : next_el);
            return;
        }
        const LocalCamera cam       = build_camera(aspect);
        const Length      pan_scale = radius * 0.0015;
        target                      = target + cam.right * (-ev.dx_px * pan_scale) + cam.up * (ev.dy_px * pan_scale);
    }

    void on_scroll(double y_offset) noexcept
    {
        const Length next = radius * std::pow(0.9, y_offset);
        const Length min_r{15.0 * metre};
        const Length max_r{1200.0 * metre};
        radius = next < min_r ? min_r : (next > max_r ? max_r : next);
    }

    bool on_key(const KeyEvent& ev) noexcept
    {
        const bool down = ev.pressed;
        switch (ev.key)
        {
            case Key::W: move_fwd = down; return true;
            case Key::S: move_back = down; return true;
            case Key::A: move_left = down; return true;
            case Key::D: move_right = down; return true;
            case Key::E: move_up = down; return true;
            case Key::Q: move_down = down; return true;
            default:     return false;
        }
    }

    void tick(double dt_sec, Dimensionless aspect) noexcept
    {
        if (dt_sec <= 0.0)
        {
            return;
        }
        const LocalCamera                     cam = build_camera(aspect);
        const Displacement<LocalTangentFrame> flat_raw{
            cam.forward.x * metre, cam.forward.y * metre, 0.0 * metre};
        const Direction<LocalTangentFrame> flat_fwd = normalize(flat_raw);
        const Length                       step     = radius * (0.65 * dt_sec);
        if (move_fwd) { target = target + flat_fwd * step; }
        if (move_back) { target = target + flat_fwd * (-step); }
        if (move_right) { target = target + cam.right * step; }
        if (move_left) { target = target + cam.right * (-step); }
        if (move_up) { target.z = target.z + step; }
        if (move_down) { target.z = target.z - step; }
    }
};

class InputRouter
{
public:
    Tool*                      active_tool{nullptr};
    OrbitCameraController&     camera;
    Length                     work_plane_z{0.0 * metre};
    std::vector<ActionBinding> bindings{
        {Key::Z, true, true, Action::Redo},
        {Key::Z, false, true, Action::Undo},
        {Key::Escape, false, false, Action::Cancel},
        {Key::L, false, false, Action::ToggleLighting},
        {Key::C, false, false, Action::ToggleContours},
        {Key::Tab, false, false, Action::ToggleTool}};
    std::vector<std::pair<Action, std::function<void()>>> callbacks{};

    InputRouter(Tool& tool, OrbitCameraController& cam) noexcept
        : active_tool(&tool),
          camera(cam) {}

    void set_active_tool(Tool& next)
    {
        if (active_tool == &next)
        {
            return;
        }
        if (active_tool != nullptr && active_tool->is_dragging())
        {
            (void)active_tool->on_cancel();
        }
        active_tool = &next;
    }

    void bind_callback(Action action, std::function<void()> fn)
    {
        callbacks.emplace_back(action, std::move(fn));
    }

    void trigger(Action action) const
    {
        for (const auto& [bound, fn] : callbacks)
        {
            if (bound == action && fn)
            {
                fn();
            }
        }
    }

    void dispatch_pointer_button(const PointerEvent& ev, Dimensionless aspect)
    {
        if (ev.button == PointerButton::Middle)
        {
            camera.middle_down = ev.pressed;
            return;
        }
        if (active_tool == nullptr)
        {
            return;
        }
        const LocalCamera         cam = camera.build_camera(aspect);
        const IntersectionContext ctx =
            build_intersection_context(ev, cam, work_plane_z);
        if (ev.pressed)
        {
            (void)active_tool->on_press(ev.button, ctx);
        }
        else
        {
            active_tool->on_release(ev.button);
        }
    }

    void dispatch_pointer_move(const PointerEvent& ev, Dimensionless aspect)
    {
        if (active_tool != nullptr && active_tool->is_dragging())
        {
            const LocalCamera         cam = camera.build_camera(aspect);
            const IntersectionContext ctx =
                build_intersection_context(ev, cam, work_plane_z);
            active_tool->on_move(ctx);
            return;
        }
        camera.on_pointer_move(ev, aspect);
    }

    void dispatch_key(const KeyEvent& ev)
    {
        if (ev.pressed && !ev.repeat)
        {
            for (const ActionBinding& b : bindings)
            {
                if (b.key == ev.key && b.shift == ev.mods.shift && b.ctrl == ev.mods.ctrl)
                {
                    if (b.action == Action::Cancel &&
                        active_tool != nullptr &&
                        active_tool->on_cancel())
                    {
                        return;
                    }
                    trigger(b.action);
                    return;
                }
            }
        }
        if (!ev.mods.ctrl)
        {
            (void)camera.on_key(ev);
        }
    }
};

} // namespace world::editor
