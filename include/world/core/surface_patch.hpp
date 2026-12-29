#pragma once

#include "world/core/surface_model.hpp"

#include <cstddef>
#include <vector>

namespace world::surface
{

struct SurfaceWindowConfig
{
    Setting<Length> window_span{
        80.0 * metre, 80.0 * metre, 20.0 * metre, 300.0 * metre,
        "surface", "window_span", "Active sliding surface patch side length"};
    Setting<Length> cell_step{
        1.0 * metre, 1.0 * metre, 0.25 * metre, 4.0 * metre,
        "surface", "window_cell_step", "Cell spacing inside the active surface window"};
    Setting<Speed> rainfall_rate{
        (2.0e-5) * (metre / second), (2.0e-5) * (metre / second),
        0.0 * (metre / second), (5.0e-4) * (metre / second),
        "weather", "rainfall_rate", "Uniform liquid precipitation rate over the active window"};
};

struct SurfacePatch
{
    std::size_t                   side{0};
    Length                        cell_step{1.0 * metre};
    std::vector<SurfaceCellState> cells{};
    std::vector<bool>             is_turf{};

    [[nodiscard]] static SurfacePatch create(
        const SurfaceWindowConfig& cfg,
        std::size_t                lane_half_cells)
    {
        const auto n = static_cast<std::size_t>(
            (cfg.window_span() / cfg.cell_step()).numerical_value_in(mpu::one));
        SurfacePatch patch{};
        patch.side      = n;
        patch.cell_step = cfg.cell_step();
        patch.cells.resize(n * n);
        patch.is_turf.resize(n * n, false);
        const std::size_t mid = n / 2u;
        for (std::size_t iy = 0; iy < n; ++iy)
        {
            const std::size_t dist = iy > mid ? (iy - mid) : (mid - iy);
            const bool        turf = dist > lane_half_cells;
            for (std::size_t ix = 0; ix < n; ++ix)
            {
                patch.is_turf[iy * n + ix] = turf;
            }
        }
        return patch;
    }
};

inline void step_surface_patch(
    SurfacePatch&              patch,
    const SurfaceWindowConfig& cfg,
    const SurfacePreset&       asphalt,
    const SurfacePreset&       turf,
    Dimensionless              lane_slope,
    Dimensionless              verge_slope,
    Duration                   dt) noexcept
{
    for (std::size_t i = 0; i < patch.cells.size(); ++i)
    {
        const bool on_turf = patch.is_turf[i];
        step_surface_cell(
            patch.cells[i],
            on_turf ? turf : asphalt,
            cfg.rainfall_rate(),
            on_turf ? verge_slope : lane_slope,
            patch.cell_step,
            dt);
    }
}

} // namespace world::surface
