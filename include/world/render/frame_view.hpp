#pragma once

#include "world/render/camera.hpp"
#include "world/render/lighting_config.hpp"
#include "world/render/patch_config.hpp"

#include <array>

namespace world::render
{

// Plain GPU upload packet packed strictly at the render boundary.
struct FrameView
{
    GpuMat4              proj{};
    std::array<float, 3> sun_dir{};
    float                direct_weight{1.0f};
    float                sky_fill{0.25f};
    float                dragging_contours{0.0f};
};

[[nodiscard]] constexpr FrameView pack_frame_view(
    const LocalCamera&    cam,
    const PatchConfig&    patch,
    const LightingConfig& light,
    bool                  is_dragging) noexcept
{
    const auto s = sun_direction(light);
    return {
        reversed_z_infinite_perspective(
            cam.vertical_fov, cam.aspect, patch.near_plane()),
        {static_cast<float>(s.x.numerical_value_in(mpu::one)),
         static_cast<float>(s.y.numerical_value_in(mpu::one)),
         static_cast<float>(s.z.numerical_value_in(mpu::one))},
        static_cast<float>(light.direct_weight().numerical_value_in(mpu::one)),
        static_cast<float>(light.sky_fill().numerical_value_in(mpu::one)),
        is_dragging ? 1.0f : 0.0f};
}

} // namespace world::render
