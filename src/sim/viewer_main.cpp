#define GLFW_INCLUDE_VULKAN
#include "vulkan_frame.hpp"
#include "world/core/alignment_draft.hpp"
#include "world/render/lighting_config.hpp"
#include "world/render/local_patch.hpp"
#include "world/render/pick_ray.hpp"

#include <GLFW/glfw3.h>

#include <filesystem>
#include <optional>
#include <vector>

namespace
{

using namespace world::units;
using namespace world::math;
using namespace world::render;

[[nodiscard]] LocalCamera make_orbit_camera(
    Position<LocalTangentFrame> target,
    Angle                       azimuth,
    Angle                       elevation,
    Length                      radius,
    Dimensionless               aspect) noexcept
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

[[nodiscard]] std::optional<Position<LocalTangentFrame>> pick_ground_point(
    GLFWwindow*        win,
    const LocalCamera& cam,
    int                fb_w,
    int                fb_h) noexcept
{
    double mx{0.0};
    double my{0.0};
    glfwGetCursorPos(win, &mx, &my);
    int win_w{0};
    int win_h{0};
    glfwGetWindowSize(win, &win_w, &win_h);
    if (win_w <= 0 || win_h <= 0 || fb_w <= 0 || fb_h <= 0)
    {
        return std::nullopt;
    }
    const Dimensionless ndc_x{((2.0 * mx / static_cast<double>(win_w)) - 1.0) * mpu::one};
    const Dimensionless ndc_y{(1.0 - (2.0 * my / static_cast<double>(win_h))) * mpu::one};
    return intersect_horizontal_plane(
        ray_from_camera(cam, ndc_x, ndc_y), Length{0.0 * metre});
}

double g_scroll_delta{0.0};

// void on_scroll(GLFWwindow*, double, double yoffset) noexcept
// {
//     g_scroll_delta += yoffset;
// }

void reupload_graded_patch(
    world::render::vk::PatchSession&                session,
    const PatchConfig&                              patch,
    const LocalCamera&                              cam,
    const world::alignment::PlanView&               plan,
    const world::alignment::AlignmentConfig&        align_cfg,
    std::span<const world::alignment::SectionStrip> left_strips,
    std::span<const world::alignment::SectionStrip> right_strips,
    Angle                                           roll,
    Length                                          road_elev)
{
    vkDeviceWaitIdle(session.dev.device);
    world::render::vk::destroy_patch_buffers(session.dev.device, session.buffers);
    const PatchMesh updated = build_local_patch(
        patch, cam, plan, align_cfg, left_strips, right_strips, roll, road_elev);
    session.buffers = world::render::vk::upload_patch_buffers(
        session.dev.physical_device, session.dev.device, updated);
}

} // namespace

int main()
{
    using namespace world::units;
    using namespace world::alignment;
    using namespace world::render;
    using namespace world::render::vk;

    if (glfwInit() != GLFW_TRUE)
    {
        return 1;
    }
    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    GLFWwindow* win = glfwCreateWindow(1280, 720, "world_sim v0.1", nullptr, nullptr);
    if (win == nullptr)
    {
        glfwTerminate();
        return 1;
    }
    Position<LocalTangentFrame> target{0.0 * metre, 0.0 * metre, 0.0 * metre};
    Length                      orbit_r{220.0 * metre};
    double                      prev_mx{0.0};
    double                      prev_my{0.0};
    glfwGetCursorPos(win, &prev_mx, &prev_my);
    bool prev_z_down{false};
    bool prev_esc_down{false};

    uint32_t                       ext_count{0u};
    const char**                   raw_exts = glfwGetRequiredInstanceExtensions(&ext_count);
    const std::vector<const char*> exts(raw_exts, raw_exts + ext_count);
    VkInstance                     instance = create_patch_instance(exts);
    VkSurfaceKHR                   surface{VK_NULL_HANDLE};
    if (instance == VK_NULL_HANDLE ||
        glfwCreateWindowSurface(instance, win, nullptr, &surface) != VK_SUCCESS)
    {
        glfwDestroyWindow(win);
        glfwTerminate();
        return 1;
    }
    int fb_w{0};
    int fb_h{0};
    glfwGetFramebufferSize(win, &fb_w, &fb_h);
    const PatchConfig   patch{};
    Angle               azim{(-1.2) * radian};
    Angle               elev{0.35 * radian};
    const Dimensionless init_aspect{
        (static_cast<double>(fb_w) / static_cast<double>(fb_h)) * mpu::one};
    LocalCamera     cam  = make_orbit_camera(target, azim, elev, orbit_r, init_aspect);
    const PatchMesh mesh = build_local_patch(patch, cam);

    const std::filesystem::path sh_dir{WORLD_SHADER_DIR};
    PatchSession                session{};
    if (!init_patch_session(
            session, instance, surface,
            {static_cast<uint32_t>(fb_w), static_cast<uint32_t>(fb_h)},
            mesh, sh_dir / "patch.vert.spv", sh_dir / "patch.frag.spv"))
    {
        glfwDestroyWindow(win);
        glfwTerminate();
        return 1;
    }
    AlignmentConfig align_cfg{};
    align_cfg.radius.set(260.0 * metre);
    AlignmentState init_state{
        {-260.0 * metre, -120.0 * metre, 0.0 * metre},
        {0.0 * metre, 140.0 * metre, 0.0 * metre},
        {260.0 * metre, -120.0 * metre, 0.0 * metre},
        align_cfg};
    const auto init_plan = build_plan_view(
        init_state.start, init_state.intersection, init_state.end, align_cfg);
    if (!init_plan.has_value())
    {
        destroy_patch_session(session);
        glfwDestroyWindow(win);
        glfwTerminate();
        return 1;
    }
    AlignmentDraftSession draft{init_state, *init_plan};
    using namespace world::surface;

    const SurfacePreset               asphalt = make_dense_asphalt_preset();
    const SurfacePreset               turf    = make_soft_turf_preset();
    const std::array<SectionStrip, 2> left_strips{{{Side::Left, Basis::Rolled, align_cfg.half_lane_width(),
                                                    0.0 * metre, -ral_normal_crown(), asphalt},
                                                   {Side::Left, Basis::Level, align_cfg.verge_width(),
                                                    0.0 * metre, -ral_verge_fall(), turf}}};
    const std::array<SectionStrip, 2> right_strips{{{Side::Right, Basis::Rolled, align_cfg.half_lane_width(),
                                                     0.0 * metre, -ral_normal_crown(), asphalt},
                                                    {Side::Right, Basis::Level, align_cfg.verge_width(),
                                                     0.0 * metre, -ral_verge_fall(), turf}}};
    const Angle                       section_roll{0.0 * radian};
    const Length                      road_elev{6.0 * metre};


    bool prev_left_down{false};
    // const Angle step_ang{0.02 * radian};
    while (glfwWindowShouldClose(win) == GLFW_FALSE)
    {
        glfwPollEvents();

        if (glfwGetKey(win, GLFW_KEY_ESCAPE) == GLFW_PRESS)
        {
            glfwSetWindowShouldClose(win, GLFW_TRUE);
        }
        double mx{0.0};
        double my{0.0};
        glfwGetCursorPos(win, &mx, &my);
        const double dmx = mx - prev_mx;
        const double dmy = my - prev_my;
        prev_mx          = mx;
        prev_my          = my;

        const bool shift_down =
            glfwGetKey(win, GLFW_KEY_LEFT_SHIFT) == GLFW_PRESS ||
            glfwGetKey(win, GLFW_KEY_RIGHT_SHIFT) == GLFW_PRESS;
        const bool ctrl_down =
            glfwGetKey(win, GLFW_KEY_LEFT_CONTROL) == GLFW_PRESS ||
            glfwGetKey(win, GLFW_KEY_RIGHT_CONTROL) == GLFW_PRESS;
        const bool mid_down =
            glfwGetMouseButton(win, GLFW_MOUSE_BUTTON_MIDDLE) == GLFW_PRESS;
        // Blender mouse orbit (MMB) and screen-plane pan (Shift + MMB)
        if (mid_down && !shift_down)
        {
            azim                = azim - (dmx * 0.005) * radian;
            const Angle next_el = elev + (dmy * 0.005) * radian;
            const Angle min_el{0.05 * radian};
            const Angle max_el{1.50 * radian};
            elev = next_el < min_el ? min_el : (next_el > max_el ? max_el : next_el);
        }
        else if (mid_down && shift_down)
        {
            const Length pan_scale = orbit_r * 0.0015;
            target                 = target + cam.right * (-dmx * pan_scale) + cam.up * (dmy * pan_scale);
        }

        if (g_scroll_delta != 0.0)
        {
            const double factor = std::pow(0.9, g_scroll_delta);
            const Length next_r = orbit_r * factor;
            const Length min_r{15.0 * metre};
            const Length max_r{1200.0 * metre};
            orbit_r        = next_r < min_r ? min_r : (next_r > max_r ? max_r : next_r);
            g_scroll_delta = 0.0;
        }
        // Camera-relative WSAD horizontal fly + Q/E vertical pivot move
        const Length                          move_step{2.5 * metre};
        const Displacement<LocalTangentFrame> flat_fwd_raw{
            cam.forward.x * metre, cam.forward.y * metre, 0.0 * metre};
        const Direction<LocalTangentFrame> flat_fwd = normalize(flat_fwd_raw);
        if (glfwGetKey(win, GLFW_KEY_W) == GLFW_PRESS)
        {
            target = target + flat_fwd * move_step;
        }
        if (glfwGetKey(win, GLFW_KEY_S) == GLFW_PRESS)
        {
            target = target + flat_fwd * (-move_step);
        }
        if (glfwGetKey(win, GLFW_KEY_D) == GLFW_PRESS)
        {
            target = target + cam.right * move_step;
        }
        if (glfwGetKey(win, GLFW_KEY_A) == GLFW_PRESS)
        {
            target = target + cam.right * (-move_step);
        }
        if (glfwGetKey(win, GLFW_KEY_E) == GLFW_PRESS)
        {
            target.z = target.z + move_step;
        }
        if (glfwGetKey(win, GLFW_KEY_Q) == GLFW_PRESS)
        {
            target.z = target.z - move_step;
        }
        // Edge-triggered Ctrl+Z (undo), Ctrl+Shift+Z (redo), and Esc (cancel drag first)
        const bool z_down = glfwGetKey(win, GLFW_KEY_Z) == GLFW_PRESS;
        if (ctrl_down && z_down && !prev_z_down)
        {
            const bool changed = shift_down ? draft.redo() : draft.undo();
            if (changed)
            {
                reupload_graded_patch(
                    session, patch, cam, draft.valid_plan, align_cfg,
                    left_strips, right_strips, section_roll, road_elev);
            }
        }
        prev_z_down         = z_down;

        const bool esc_down = glfwGetKey(win, GLFW_KEY_ESCAPE) == GLFW_PRESS;
        if (esc_down && !prev_esc_down)
        {
            if (draft.dragging)
            {
                draft.cancel();
            }
            else
            {
                glfwSetWindowShouldClose(win, GLFW_TRUE);
            }
        }
        prev_esc_down       = esc_down;

        const bool overcast = glfwGetKey(win, GLFW_KEY_L) == GLFW_PRESS;
        const bool contours = glfwGetKey(win, GLFW_KEY_C) == GLFW_PRESS;

        int w{0};
        int h{0};
        glfwGetFramebufferSize(win, &w, &h);
        if (w <= 0 || h <= 0)
        {
            continue;
        }
        const VkExtent2D cur{static_cast<uint32_t>(w), static_cast<uint32_t>(h)};
        if (cur.width != session.swapchain.extent.width ||
            cur.height != session.swapchain.extent.height)
        {
            (void)resize_patch_session(session, cur);
        }
        const Dimensionless aspect{
            (static_cast<double>(w) / static_cast<double>(h)) * mpu::one};
        cam                   = make_orbit_camera(target, azim, elev, orbit_r, aspect);
        const bool left_down  = glfwGetMouseButton(win, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS;
        const bool right_down = glfwGetMouseButton(win, GLFW_MOUSE_BUTTON_RIGHT) == GLFW_PRESS;
        const auto cursor_pt  = pick_ground_point(win, cam, w, h);

        if (left_down && !prev_left_down && cursor_pt.has_value())
        {
            const Length dx   = cursor_pt->x - draft.valid_plan.intersection.x;
            const Length dy   = cursor_pt->y - draft.valid_plan.intersection.y;
            const Length dist = mpu::hypot(dx, dy);
            std::fprintf(
                stderr, "click=(%.1f, %.1f) dist=%.1f m\n",
                cursor_pt->x.numerical_value_in(metre),
                cursor_pt->y.numerical_value_in(metre),
                dist.numerical_value_in(metre));
            if (dist <= Length{60.0 * metre})
            {
                draft.begin_drag();
            }
        }
        else if (draft.dragging && right_down)
        {
            draft.cancel();
        }
        else if (draft.dragging && left_down && cursor_pt.has_value())
        {
            draft.drag_intersection(*cursor_pt);
        }
        else if (draft.dragging && !left_down)
        {
            if (draft.commit())
            {
                vkDeviceWaitIdle(session.dev.device);
                destroy_patch_buffers(session.dev.device, session.buffers);
                const PatchMesh updated = build_local_patch(
                    patch, cam, draft.valid_plan, align_cfg,
                    left_strips, right_strips, section_roll, road_elev);

                session.buffers = upload_patch_buffers(
                    session.dev.physical_device, session.dev.device, updated);
            }
        }
        prev_left_down = left_down;

        const LightingConfig light =
            overcast ? make_overcast_preset() : make_raking_sun_preset();
        const VulkanFramePush push = pack_vulkan_push(cam, patch, light, contours);
        const VkResult        res  = draw_patch_session(session, push);
        if (res == VK_ERROR_OUT_OF_DATE_KHR || res == VK_SUBOPTIMAL_KHR)
        {
            (void)resize_patch_session(session, cur);
        }
    }

    destroy_patch_session(session);
    glfwDestroyWindow(win);
    glfwTerminate();
    return 0;
}
