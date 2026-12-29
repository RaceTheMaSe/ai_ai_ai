#pragma once

#include "world/core/alignment_project.hpp"
#include "world/core/cross_section.hpp"
#include "world/core/hill_bead.hpp"
#include "world/core/units.hpp"
#include "world/render/camera.hpp"
#include "world/render/patch_config.hpp"
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace world::render {

enum class GroundSurfaceTag : std::uint8_t {
    NaturalGround = 0,
    Asphalt       = 1,
    TurfVerge     = 2,
    CutFillSlope  = 3
};

// Approximation: smooth quartic bump placeholder for starter visual checks.
[[nodiscard]] constexpr Length sample_starter_ground_z(
    Length x,
    Length y,
    const PatchConfig& cfg
) noexcept {
    const Length half = 0.5 * cfg.span();
    const Dimensionless nx = x / half;
    const Dimensionless ny = y / half;
    const Dimensionless r2 = nx * nx + ny * ny;
    if (r2 >= 1.0 * mpu::one) {
        return 0.0 * metre;
    }
    const Dimensionless dome = 1.0 * mpu::one - r2;
    return cfg.peak_height() * dome * dome;
}

struct GradedSample {
    Length z{0.0 * metre};
    GroundSurfaceTag tag{GroundSurfaceTag::NaturalGround};
    Length signed_lateral{0.0 * metre};
};

struct PatchVertex {
    std::array<float, 3> view_pos_m{};
    std::array<float, 3> normal{};
    float surface_tag{0.0f};
    float signed_lat_m{0.0f};
};

struct PatchMesh {
    std::vector<PatchVertex> vertices{};
    std::vector<std::uint32_t> indices{};
};
[[nodiscard]] inline GradedSample sample_graded_ground(
    Length x,
    Length y,
    const PatchConfig& patch,
    const world::alignment::PlanView& plan,
    const world::alignment::AlignmentConfig& cfg,
    const world::alignment::HillBead& hill,
    std::span<const world::alignment::SectionStrip> left_strips,
    std::span<const world::alignment::SectionStrip> right_strips,
    Angle roll
) noexcept {
    using namespace world::alignment;

    const Length base_z = sample_starter_ground_z(x, y, patch);
    const PlanProjection proj = project_onto_plan(plan, x, y);
    const Length road_elev = world::alignment::eval_hill_z(hill, proj.arc_pos);
    const Length abs_lat = mpu::abs(proj.signed_lateral);
    const bool is_left = proj.signed_lateral >= Length{0.0 * metre};
    const auto active = is_left ? left_strips : right_strips;

    const SectionSample outer = sample_side_strips(active, Length{1e6 * metre}, roll);
    const Length hinge = mpu::abs(outer.lateral_t);
    if (abs_lat <= hinge) {
        const SectionSample inside = sample_side_strips(active, abs_lat, roll);
        const GroundSurfaceTag tag = (abs_lat <= cfg.half_lane_width())
            ? GroundSurfaceTag::Asphalt
            : GroundSurfaceTag::TurfVerge;
        return {road_elev + inside.height_offset, tag};
    }

    const Length hinge_z = road_elev + outer.height_offset;
    const Length out = abs_lat - hinge;
    const Length cut_z = hinge_z + cfg.side_slope() * out;
    const Length fill_z = hinge_z - cfg.side_slope() * out;
    if (hinge_z < base_z && cut_z < base_z) {
        return {cut_z, GroundSurfaceTag::CutFillSlope};
    }
    if (hinge_z > base_z && fill_z > base_z) {
        return {fill_z, GroundSurfaceTag::CutFillSlope};
    }
    return {base_z, GroundSurfaceTag::NaturalGround};
}
[[nodiscard]] inline Length sample_graded_ground_z(
    Length x,
    Length y,
    const PatchConfig& patch,
    const world::alignment::PlanView& plan,
    const world::alignment::AlignmentConfig& cfg,
    const world::alignment::HillBead& hill,
    std::span<const world::alignment::SectionStrip> left_strips,
    std::span<const world::alignment::SectionStrip> right_strips,
    Angle roll
) noexcept {
    return sample_graded_ground(
        x, y, patch, plan, cfg, hill, left_strips, right_strips, roll
    ).z;
}
[[nodiscard]] inline PatchMesh build_local_patch(
    const PatchConfig& cfg,
    const LocalCamera&
) {
    const auto cells = static_cast<std::size_t>(
        (cfg.span() / cfg.cell_step()).numerical_value_in(mpu::one)
    );
    const std::size_t side = cells + 1u;
    const Length half = 0.5 * cfg.span();
    const Length step = cfg.cell_step();

    PatchMesh mesh{};
    mesh.vertices.reserve(side * side);
    mesh.indices.reserve(cells * cells * 6u);

    for (std::size_t iy = 0; iy < side; ++iy) {
        const Length y = -half + static_cast<double>(iy) * step;
        for (std::size_t ix = 0; ix < side; ++ix) {
            const Length x = -half + static_cast<double>(ix) * step;
            const Length z = sample_starter_ground_z(x, y, cfg);
            const Length dzdx = sample_starter_ground_z(x + step, y, cfg)
                              - sample_starter_ground_z(x - step, y, cfg);
            const Length dzdy = sample_starter_ground_z(x, y + step, cfg)
                              - sample_starter_ground_z(x, y - step, cfg);
            const Direction<LocalTangentFrame> n = normalize(
                Displacement<LocalTangentFrame>{-dzdx, -dzdy, 2.0 * step}
            );
            mesh.vertices.push_back({
                {
                    static_cast<float>(x.numerical_value_in(metre)),
                    static_cast<float>(y.numerical_value_in(metre)),
                    static_cast<float>(z.numerical_value_in(metre))
                },
                {
                    static_cast<float>(n.x.numerical_value_in(mpu::one)),
                    static_cast<float>(n.y.numerical_value_in(mpu::one)),
                    static_cast<float>(n.z.numerical_value_in(mpu::one))
                },
                static_cast<float>(GroundSurfaceTag::NaturalGround)
            });
        }
    }
    for (std::size_t iy = 0; iy < cells; ++iy) {
        for (std::size_t ix = 0; ix < cells; ++ix) {
            const auto i0 = static_cast<std::uint32_t>(iy * side + ix);
            const auto i1 = i0 + 1u;
            const auto i2 = i0 + static_cast<std::uint32_t>(side);
            const auto i3 = i2 + 1u;
            mesh.indices.insert(mesh.indices.end(), {i0, i1, i3, i0, i3, i2});
        }
    }
    return mesh;
}
[[nodiscard]] inline PatchMesh build_local_patch(
    const PatchConfig& cfg,
    const LocalCamera&,
    const world::alignment::PlanView& plan,
    const world::alignment::AlignmentConfig& align_cfg,
    const world::alignment::HillBead& hill,
    std::span<const world::alignment::SectionStrip> left_strips,
    std::span<const world::alignment::SectionStrip> right_strips,
    Angle roll
) {
    const auto cells = static_cast<std::size_t>(
        (cfg.span() / cfg.cell_step()).numerical_value_in(mpu::one)
    );
    const std::size_t side = cells + 1u;
    const Length half = 0.5 * cfg.span();
    const Length step = cfg.cell_step();
    auto eval_pt = [&](Length px, Length py) noexcept {
        return sample_graded_ground(
            px, py, cfg, plan, align_cfg, hill, left_strips, right_strips, roll
        );
    };

    PatchMesh mesh{};
    mesh.vertices.reserve(side * side);
    mesh.indices.reserve(cells * cells * 6u);
// include/world/render/local_patch.hpp (inside graded build_local_patch)
    std::vector<GradedSample> grid(side * side);
    for (std::size_t iy = 0; iy < side; ++iy) {
        const Length y = -half + static_cast<double>(iy) * step;
        for (std::size_t ix = 0; ix < side; ++ix) {
            const Length x = -half + static_cast<double>(ix) * step;
            grid[iy * side + ix] = eval_pt(x, y);
        }
    }

    for (std::size_t iy = 0; iy < side; ++iy) {
        const Length y = -half + static_cast<double>(iy) * step;
        const std::size_t ym = iy > 0u ? iy - 1u : 0u;
        const std::size_t yp = iy + 1u < side ? iy + 1u : side - 1u;
        for (std::size_t ix = 0; ix < side; ++ix) {
            const Length x = -half + static_cast<double>(ix) * step;
            const std::size_t xm = ix > 0u ? ix - 1u : 0u;
            const std::size_t xp = ix + 1u < side ? ix + 1u : side - 1u;
            const GradedSample& center = grid[iy * side + ix];
            const Length dzdx = grid[iy * side + xp].z - grid[iy * side + xm].z;
            const Length dzdy = grid[yp * side + ix].z - grid[ym * side + ix].z;
            const Direction<LocalTangentFrame> n = normalize(
                Displacement<LocalTangentFrame>{-dzdx, -dzdy, 2.0 * step}
            );
            mesh.vertices.push_back({
                {
                    static_cast<float>(x.numerical_value_in(metre)),
                    static_cast<float>(y.numerical_value_in(metre)),
                    static_cast<float>(center.z.numerical_value_in(metre))
                },
                {
                    static_cast<float>(n.x.numerical_value_in(mpu::one)),
                    static_cast<float>(n.y.numerical_value_in(mpu::one)),
                    static_cast<float>(n.z.numerical_value_in(mpu::one))
                },
                static_cast<float>(center.tag),
                static_cast<float>(center.signed_lateral.numerical_value_in(metre))
            });
        }
    }

    for (std::size_t iy = 0; iy < cells; ++iy) {
        for (std::size_t ix = 0; ix < cells; ++ix) {
            const auto i0 = static_cast<std::uint32_t>(iy * side + ix);
            const auto i1 = i0 + 1u;
            const auto i2 = i0 + static_cast<std::uint32_t>(side);
            const auto i3 = i2 + 1u;
            mesh.indices.insert(mesh.indices.end(), {i0, i1, i3, i0, i3, i2});
        }
    }
    return mesh;
}

} // namespace world::render
