#pragma once

#include "world/core/single_bend.hpp"
#include "world/core/units.hpp"
#include "world/render/camera.hpp"
#include "world/render/patch_config.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace world::render
{

// Approximation: smooth quartic bump placeholder for Milestone 1 visual verification only.
[[nodiscard]] constexpr Length sample_starter_ground_z(
    Length             x,
    Length             y,
    const PatchConfig& cfg) noexcept
{
    const Length        half = 0.5 * cfg.span();
    const Dimensionless nx   = x / half;
    const Dimensionless ny   = y / half;
    const Dimensionless r2   = nx * nx + ny * ny;
    if (r2 >= 1.0 * mpu::one)
    {
        return 0.0 * metre;
    }
    const Dimensionless dome = 1.0 * mpu::one - r2;
    return cfg.peak_height() * dome * dome;
}

struct PatchVertex
{
    std::array<float, 3> view_pos_m{};
    std::array<float, 3> normal{};
};

struct PatchMesh
{
    std::vector<PatchVertex>   vertices{};
    std::vector<std::uint32_t> indices{};
};

[[nodiscard]] inline PatchMesh build_local_patch(
    const PatchConfig& cfg,
    const LocalCamera& cam)
{
    const auto cells = static_cast<std::size_t>(
        (cfg.span() / cfg.cell_step()).numerical_value_in(mpu::one));
    const std::size_t side = cells + 1u;
    const Length      half = 0.5 * cfg.span();
    const Length      step = cfg.cell_step();

    PatchMesh mesh{};
    mesh.vertices.reserve(side * side);
    mesh.indices.reserve(cells * cells * 6u);

    for (std::size_t iy = 0; iy < side; ++iy)
    {
        const Length y = -half + static_cast<double>(iy) * step;
        for (std::size_t ix = 0; ix < side; ++ix)
        {
            const Length x                          = -half + static_cast<double>(ix) * step;
            const Length z                          = sample_starter_ground_z(x, y, cfg);

            const Length                       dzdx = sample_starter_ground_z(x + step, y, cfg) - sample_starter_ground_z(x - step, y, cfg);
            const Length                       dzdy = sample_starter_ground_z(x, y + step, cfg) - sample_starter_ground_z(x, y - step, cfg);
            const Direction<LocalTangentFrame> n    = normalize(
                Displacement<LocalTangentFrame>{-dzdx, -dzdy, 2.0 * step});
            mesh.vertices.push_back({camera_relative_f32({x, y, z}, cam),
                                     {static_cast<float>(n.x.numerical_value_in(mpu::one)),
                                      static_cast<float>(n.y.numerical_value_in(mpu::one)),
                                      static_cast<float>(n.z.numerical_value_in(mpu::one))}});
        }
    }

    for (std::size_t iy = 0; iy < cells; ++iy)
    {
        for (std::size_t ix = 0; ix < cells; ++ix)
        {
            const auto i0 = static_cast<std::uint32_t>(iy * side + ix);
            const auto i1 = i0 + 1u;
            const auto i2 = i0 + static_cast<std::uint32_t>(side);
            const auto i3 = i2 + 1u;
            mesh.indices.insert(mesh.indices.end(), {i0, i1, i3, i0, i3, i2});
        }
    }
    return mesh;
}

// Stamps the crowned two-lane cross-section and cut/fill side slope into the patch.
// Approximation: coarse uniform sampling along total_len for Milestone 2 patch bake.
[[nodiscard]] inline Length sample_graded_ground_z(
    Length                         x,
    Length                         y,
    const PatchConfig&             patch,
    const world::bend::SingleBend& bend,
    const world::bend::BendConfig& cfg,
    Length                         road_elev) noexcept
{
    const Length  base_z = sample_starter_ground_z(x, y, patch);
    Area          best_d2{1e12 * (metre * metre)};
    Length        signed_lat{0.0 * metre};
    constexpr int samples = 80;
    for (int i = 0; i <= samples; ++i)
    {
        const Length s  = bend.total_len * (static_cast<double>(i) / samples);
        const auto   pt = world::bend::sample_bend(bend, s);
        const Length dx = x - pt.pos.x;
        const Length dy = y - pt.pos.y;
        const Area   d2 = dx * dx + dy * dy;
        if (d2 < best_d2)
        {
            best_d2    = d2;
            signed_lat = -sin(pt.heading) * dx + cos(pt.heading) * dy;
        }
    }
    const Length abs_lat = mpu::abs(signed_lat);
    const Length hw      = cfg.half_lane_width();
    const Length hinge   = hw + cfg.verge_width();
    if (abs_lat <= hw)
    {
        return road_elev - world::bend::ral_normal_crown() * abs_lat;
    }
    const Length crown_drop = world::bend::ral_normal_crown() * hw;
    if (abs_lat <= hinge)
    {
        return road_elev - crown_drop - world::bend::ral_verge_fall() * (abs_lat - hw);
    }
    const Length hinge_z = road_elev - crown_drop - world::bend::ral_verge_fall() * cfg.verge_width();
    const Length out     = abs_lat - hinge;
    const Length cut_z   = hinge_z + cfg.side_slope() * out;
    const Length fill_z  = hinge_z - cfg.side_slope() * out;
    if (hinge_z < base_z && cut_z < base_z)
    {
        return cut_z;
    }
    if (hinge_z > base_z && fill_z > base_z)
    {
        return fill_z;
    }
    return base_z;
}

} // namespace world::render
