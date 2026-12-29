#define GLFW_INCLUDE_VULKAN
#include "vulkan_frame.hpp"
#include "world/core/alignment_draft.hpp"
#include "world/core/cross_section.hpp"
#include "world/core/hill_bead.hpp"
#include "world/editor/router.hpp"
#include "world/editor/vertical_bead_tool.hpp"
#include "world/render/lighting_config.hpp"
#include "world/render/local_patch.hpp"

#include <GLFW/glfw3.h>

#include <array>
#include <filesystem>
#include <span>
#include <vector>

namespace
{

using namespace world::units;
using namespace world::alignment;
using namespace world::surface;
using namespace world::render;
using namespace world::render::vk;
using namespace world::editor;
using world::alignment::HillBead;

[[nodiscard]] Mods translate_mods(int raw) noexcept
{
    return {
        (raw & GLFW_MOD_SHIFT) != 0,
        (raw & GLFW_MOD_CONTROL) != 0,
        (raw & GLFW_MOD_ALT) != 0};
}

[[nodiscard]] Mods poll_mods(GLFWwindow* win) noexcept
{
    return {
        glfwGetKey(win, GLFW_KEY_LEFT_SHIFT) == GLFW_PRESS ||
            glfwGetKey(win, GLFW_KEY_RIGHT_SHIFT) == GLFW_PRESS,
        glfwGetKey(win, GLFW_KEY_LEFT_CONTROL) == GLFW_PRESS ||
            glfwGetKey(win, GLFW_KEY_RIGHT_CONTROL) == GLFW_PRESS,
        glfwGetKey(win, GLFW_KEY_LEFT_ALT) == GLFW_PRESS ||
            glfwGetKey(win, GLFW_KEY_RIGHT_ALT) == GLFW_PRESS};
}

[[nodiscard]] Key translate_key(int key) noexcept
{
    switch (key)
    {
        case GLFW_KEY_W:      return Key::W;
        case GLFW_KEY_A:      return Key::A;
        case GLFW_KEY_S:      return Key::S;
        case GLFW_KEY_D:      return Key::D;
        case GLFW_KEY_Q:      return Key::Q;
        case GLFW_KEY_E:      return Key::E;
        case GLFW_KEY_Z:      return Key::Z;
        case GLFW_KEY_L:      return Key::L;
        case GLFW_KEY_C:      return Key::C;
        case GLFW_KEY_TAB:    return Key::Tab;
        case GLFW_KEY_ESCAPE: return Key::Escape;
        default:              return Key::Unknown;
    }
}

[[nodiscard]] PointerButton translate_button(int btn) noexcept
{
    switch (btn)
    {
        case GLFW_MOUSE_BUTTON_LEFT:   return PointerButton::Left;
        case GLFW_MOUSE_BUTTON_MIDDLE: return PointerButton::Middle;
        case GLFW_MOUSE_BUTTON_RIGHT:  return PointerButton::Right;
        default:                       return PointerButton::None;
    }
}

struct AppHost
{
    InputRouter& router;
    double       last_x{0.0};
    double       last_y{0.0};
    bool         has_cursor{false};
    bool         overcast{false};
    bool         contours{false};
    bool         scene_dirty{true};
    bool         quit_requested{false};

    [[nodiscard]] Dimensionless window_aspect(GLFWwindow* win) const noexcept
    {
        int w{1};
        int h{1};
        glfwGetWindowSize(win, &w, &h);
        const double sw = w > 0 ? static_cast<double>(w) : 1.0;
        const double sh = h > 0 ? static_cast<double>(h) : 1.0;
        return (sw / sh) * mpu::one;
    }
};

void install_glfw_callbacks(GLFWwindow* win, AppHost& host) noexcept
{
    glfwSetWindowUserPointer(win, &host);

    glfwSetCursorPosCallback(win, [](GLFWwindow* w, double x, double y) {
        auto* h = static_cast<AppHost*>(glfwGetWindowUserPointer(w));
        int   win_w{1};
        int   win_h{1};
        glfwGetWindowSize(w, &win_w, &win_h);
        const double dx = h->has_cursor ? (x - h->last_x) : 0.0;
        const double dy = h->has_cursor ? (y - h->last_y) : 0.0;
        h->last_x       = x;
        h->last_y       = y;
        h->has_cursor   = true;
        h->router.dispatch_pointer_move(
            {PointerButton::None, false, x, y, dx, dy,
             static_cast<double>(win_w), static_cast<double>(win_h), poll_mods(w)},
            h->window_aspect(w));
    });

    glfwSetMouseButtonCallback(win, [](GLFWwindow* w, int button, int action, int mods) {
        auto*  h = static_cast<AppHost*>(glfwGetWindowUserPointer(w));
        double x{0.0};
        double y{0.0};
        glfwGetCursorPos(w, &x, &y);
        int win_w{1};
        int win_h{1};
        glfwGetWindowSize(w, &win_w, &win_h);
        h->router.dispatch_pointer_button(
            {translate_button(button), action == GLFW_PRESS, x, y, 0.0, 0.0,
             static_cast<double>(win_w), static_cast<double>(win_h), translate_mods(mods)},
            h->window_aspect(w));
    });

    glfwSetScrollCallback(win, [](GLFWwindow* w, double, double yoff) {
        auto* h = static_cast<AppHost*>(glfwGetWindowUserPointer(w));
        h->router.camera.on_scroll(yoff);
    });

    glfwSetKeyCallback(win, [](GLFWwindow* w, int key, int, int action, int mods) {
        auto* h = static_cast<AppHost*>(glfwGetWindowUserPointer(w));
        if (action == GLFW_REPEAT)
        {
            return;
        }
        h->router.dispatch_key(
            {translate_key(key), action == GLFW_PRESS, false, translate_mods(mods)});
    });
}

} // namespace

int main()
{
    if (glfwInit() != GLFW_TRUE)
    {
        return 1;
    }
    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    GLFWwindow* win = glfwCreateWindow(1280, 720, "world_sim editor", nullptr, nullptr);
    if (win == nullptr)
    {
        glfwTerminate();
        return 1;
    }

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

    PatchConfig patch{};
    patch.peak_height.set(45.0 * metre);
    AlignmentConfig align_cfg{};
    align_cfg.radius.set(220.0 * metre);
    AlignmentState init_state{
        {-200.0 * metre, -160.0 * metre, 0.0 * metre},
        {0.0 * metre, 0.0 * metre, 0.0 * metre},
        {200.0 * metre, -160.0 * metre, 0.0 * metre},
        align_cfg};
    const auto init_plan = build_plan_view(
        init_state.start, init_state.intersection, init_state.end, align_cfg);
    if (!init_plan.has_value())
    {
        glfwDestroyWindow(win);
        glfwTerminate();
        return 1;
    }
    AlignmentDraftSession draft{init_state, *init_plan};
    HillBead              hill{};
    SelectionSet          selection{};
    AlignmentTool         align_tool{draft, selection, 1u};
    VerticalBeadTool      vertical_tool{draft.valid_plan, hill, selection, 1u};
    OrbitCameraController cam_ctrl{};
    InputRouter           router{align_tool, cam_ctrl};
    AppHost               host{router};

    align_tool.on_scene_changed = [&] {
        host.scene_dirty = true;
    };
    vertical_tool.on_scene_changed = [&] {
        host.scene_dirty = true;
    };
    router.bind_callback(Action::Undo, [&] {
        if (draft.undo())
        {
            host.scene_dirty = true;
        }
    });
    router.bind_callback(Action::Redo, [&] {
        if (draft.redo())
        {
            host.scene_dirty = true;
        }
    });
    router.bind_callback(Action::ToggleTool, [&] {
        Tool& next = (router.active_tool == &align_tool) ? static_cast<Tool&>(vertical_tool) : static_cast<Tool&>(align_tool);
        router.set_active_tool(next);
    });
    router.bind_callback(Action::ToggleLighting, [&] { host.overcast = !host.overcast; });
    router.bind_callback(Action::ToggleContours, [&] { host.contours = !host.contours; });
    router.bind_callback(Action::Cancel, [&] { host.quit_requested = true; });
    install_glfw_callbacks(win, host);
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
    const Angle                       roll{0.0 * radian};

    int fb_w{1};
    int fb_h{1};
    glfwGetFramebufferSize(win, &fb_w, &fb_h);
    const LocalCamera start_cam = cam_ctrl.build_camera(host.window_aspect(win));
    const PatchMesh   init_mesh = build_local_patch(
        patch, start_cam, draft.valid_plan, align_cfg,
        hill, left_strips, right_strips, roll);
    host.scene_dirty = false;

    const std::filesystem::path sh_dir{WORLD_SHADER_DIR};
    PatchSession                session{};
    if (!init_patch_session(
            session, instance, surface,
            {static_cast<uint32_t>(fb_w), static_cast<uint32_t>(fb_h)},
            init_mesh, sh_dir / "patch.vert.spv", sh_dir / "patch.frag.spv"))
    {
        glfwDestroyWindow(win);
        glfwTerminate();
        return 1;
    }
    double prev_time = glfwGetTime();
    while (glfwWindowShouldClose(win) == GLFW_FALSE && !host.quit_requested)
    {
        glfwPollEvents();
        const double now = glfwGetTime();
        const double dt  = now - prev_time;
        prev_time        = now;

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

        const Dimensionless aspect = host.window_aspect(win);
        cam_ctrl.tick(dt, aspect);
        const LocalCamera cam = cam_ctrl.build_camera(aspect);

        if (host.scene_dirty)
        {
            vkDeviceWaitIdle(session.dev.device);
            destroy_patch_buffers(session.dev.device, session.buffers);
            const PatchMesh rebuilt = build_local_patch(
                patch, cam, draft.valid_plan, align_cfg,
                hill, left_strips, right_strips, roll);
            session.buffers = upload_patch_buffers(
                session.dev.physical_device, session.dev.device, rebuilt);
            host.scene_dirty = false;
        }

        const LightingConfig light =
            host.overcast ? make_overcast_preset() : make_raking_sun_preset();
        VulkanFramePush push =
            pack_vulkan_push(cam, patch, light, host.contours);
        push.intersection_xy_m = {
            static_cast<float>(draft.valid_plan.intersection.x.numerical_value_in(metre)),
            static_cast<float>(draft.valid_plan.intersection.y.numerical_value_in(metre))};
        const PlanSample bead_pt = sample_plan_view(draft.valid_plan, hill.pvi_arc());
        push.vertical_xy_m       = {
            static_cast<float>(bead_pt.pos.x.numerical_value_in(metre)),
            static_cast<float>(bead_pt.pos.y.numerical_value_in(metre))};

        const VkResult res = draw_patch_session(session, push);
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
