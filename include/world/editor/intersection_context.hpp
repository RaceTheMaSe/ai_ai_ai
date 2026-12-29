#pragma once

#include "world/core/linear_algebra.hpp"
#include "world/editor/events.hpp"
#include "world/render/pick_ray.hpp"

#include <cstdint>
#include <optional>
#include <variant>

namespace world::editor
{

using namespace world::units;
using namespace world::math;
using namespace world::render;

struct AlignmentIntersectionTarget
{
    std::uint32_t alignment_id{0u};
};

struct VerticalIntersectionTarget
{
    std::uint32_t alignment_id{0u};
};

struct StripEdgeTarget
{
    std::uint32_t alignment_id{0u};
    std::uint8_t  side{0u}; // 0 = Left, 1 = Right
    std::uint32_t strip_index{0u};
};

using SelectionItem = std::variant<
    std::monostate,
    AlignmentIntersectionTarget,
    VerticalIntersectionTarget,
    StripEdgeTarget>;

struct SelectionSet
{
    SelectionItem active{};

    [[nodiscard]] constexpr bool empty() const noexcept
    {
        return std::holds_alternative<std::monostate>(active);
    }

    constexpr void clear() noexcept
    {
        active = std::monostate{};
    }
};

// Computed once per pointer event before dispatching into the active Tool.
struct IntersectionContext
{
    Ray3                                       ray{};
    std::optional<Position<LocalTangentFrame>> work_plane_hit{};
    Mods                                       mods{};
};

[[nodiscard]] constexpr IntersectionContext build_intersection_context(
    const PointerEvent& ev,
    const LocalCamera&  cam,
    Length              work_plane_z) noexcept
{
    IntersectionContext ctx{};
    ctx.mods = ev.mods;
    if (ev.view_w_px <= 0.0 || ev.view_h_px <= 0.0)
    {
        return ctx;
    }
    const Dimensionless ndc_x{((2.0 * ev.x_px / ev.view_w_px) - 1.0) * mpu::one};
    const Dimensionless ndc_y{(1.0 - (2.0 * ev.y_px / ev.view_h_px)) * mpu::one};
    ctx.ray            = ray_from_camera(cam, ndc_x, ndc_y);
    ctx.work_plane_hit = intersect_horizontal_plane(ctx.ray, work_plane_z);
    return ctx;
}

} // namespace world::editor
