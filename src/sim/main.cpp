#include "world/core/alignment_draft.hpp"
#include "world/core/alignment_project.hpp"
#include "world/core/cross_section.hpp"
#include "world/render/local_patch.hpp"
#include "world/render/pick_ray.hpp"
#include <array>
#include <cassert>

#pragma GCC diagnostic ignored "-Wunused-but-set-variable"

int main() {
    using namespace world::units;
    using namespace world::math;
    using namespace world::alignment;
    using namespace world::surface;
    using namespace world::render;

    AlignmentConfig cfg{};
    cfg.radius.set(260.0 * metre);
    const auto plan = build_plan_view(
        {-260.0 * metre, -120.0 * metre, 0.0 * metre},
        {   0.0 * metre,  140.0 * metre, 0.0 * metre},
        { 260.0 * metre, -120.0 * metre, 0.0 * metre},
        cfg
    );
    assert(plan.has_value());
    const PlanSample mid = sample_plan_view(*plan, 0.5 * plan->total_len);
    const PlanProjection hit = project_onto_plan(*plan, mid.pos.x, mid.pos.y);
    assert(mpu::abs(hit.distance) < Length{1e-3 * metre});
    assert(mpu::abs(hit.signed_lateral) < Length{1e-3 * metre});

    const SurfacePreset asphalt = make_dense_asphalt_preset();
    const std::array<SectionStrip, 2> right_strips{{
        {Side::Right, Basis::Rolled, 3.50 * metre, 0.0 * metre, -0.025 * mpu::one, asphalt},
        {Side::Right, Basis::Level,  0.02 * metre, 0.0 * metre,  6.000 * mpu::one, asphalt}
    }};
    const Angle bank{0.10 * radian};
    const SectionSample on_lane = sample_side_strips(right_strips, 1.75 * metre, bank);
    const SectionSample on_curb = sample_side_strips(right_strips, 3.50 * metre, bank);
    assert(on_lane.surface != nullptr && on_curb.height_offset > on_lane.height_offset);
    LocalCamera cam{};
    cam.pos = {0.0 * metre, -120.0 * metre, 40.0 * metre};
    cam.right = {1.0 * mpu::one, 0.0 * mpu::one, 0.0 * mpu::one};
    cam.forward = normalize(Displacement<LocalTangentFrame>{
        0.0 * metre, 120.0 * metre, -40.0 * metre
    });
    cam.up = normalize(Displacement<LocalTangentFrame>{
        0.0 * metre, 40.0 * metre, 120.0 * metre
    });
    const Ray3 center_ray = ray_from_camera(cam, 0.0 * mpu::one, 0.0 * mpu::one);
    const auto ground_pt = intersect_horizontal_plane(center_ray, Length{0.0 * metre});
    const auto plumb_z = intersect_vertical_line(
        center_ray, Length{0.0 * metre}, Length{0.0 * metre}
    );
    assert(ground_pt.has_value() && plumb_z.has_value());
    assert(mpu::abs(*plumb_z) < Length{1e-3 * metre});
    return 0;
}
