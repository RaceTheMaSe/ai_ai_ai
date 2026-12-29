#pragma once

#include "world/core/alignment_config.hpp"
#include "world/core/linear_algebra.hpp"

#include <array>
#include <cmath>
#include <numbers>
#include <optional>

namespace world::alignment
{

using namespace world::math;

struct PlanSample
{
    Position<LocalTangentFrame> pos{};
    Angle                       heading{};
    Curvature                   curvature{};
};

// Symmetric clothoid-arc-clothoid alignment between start -> intersection -> end.
// Approximation: 8-point Gauss-Legendre Fresnel quadrature per clothoid leg.
struct PlanView
{
    Position<LocalTangentFrame> start{};
    Position<LocalTangentFrame> intersection{};
    Position<LocalTangentFrame> end{};
    Angle                       hdg_in{};
    Angle                       hdg_out{};
    Length                      leg_in{};
    Length                      clothoid_len{};
    Length                      arc_len{};
    Length                      leg_out{};
    Length                      total_len{};
    Curvature                   signed_k{};
    Position<LocalTangentFrame> ts{};
    Position<LocalTangentFrame> sc{};
    Position<LocalTangentFrame> cs{};
    Position<LocalTangentFrame> st{};
};

[[nodiscard]] constexpr Displacement<LocalTangentFrame> integrate_clothoid(
    Angle         hdg0,
    Curvature     k0,
    CurvatureRate rate,
    Length        s) noexcept
{
    constexpr std::array<double, 8> xi{
        -0.96028985649753623, -0.79666647741362674,
        -0.52553240991632899, -0.18343464249564980,
        0.18343464249564980, 0.52553240991632899,
        0.79666647741362674, 0.96028985649753623};
    constexpr std::array<double, 8> w{
        0.10122853629037626, 0.22238103445337447,
        0.31370664587788729, 0.36268378337836198,
        0.36268378337836198, 0.31370664587788729,
        0.22238103445337447, 0.10122853629037626};
    const Length half = 0.5 * s;
    Length       dx{0.0 * metre};
    Length       dy{0.0 * metre};
    for (std::size_t i = 0; i < xi.size(); ++i)
    {
        const Length u  = half * (1.0 + xi[i]);
        const Angle  th = hdg0 + k0 * u + 0.5 * rate * u * u;
        dx += (half * w[i]) * cos(th);
        dy += (half * w[i]) * sin(th);
    }
    return {dx, dy, 0.0 * metre};
}

[[nodiscard]] inline std::optional<PlanView> build_plan_view(
    Position<LocalTangentFrame> start,
    Position<LocalTangentFrame> intersection,
    Position<LocalTangentFrame> end,
    const AlignmentConfig&      cfg) noexcept
{
    const auto   d1     = intersection - start;
    const auto   d2     = end - intersection;
    const Length avail1 = mpu::hypot(d1.x, d1.y);
    const Length avail2 = mpu::hypot(d2.x, d2.y);
    if (avail1 <= 1.0 * metre || avail2 <= 1.0 * metre)
    {
        return std::nullopt;
    }

    const Angle h1    = atan2(d1.y, d1.x);
    const Angle h2    = atan2(d2.y, d2.x);
    const Angle delta = (std::remainder(
                            (h2 - h1).numerical_value_in(radian), 2.0 * std::numbers::pi)) *
        radian;
    const Angle abs_delta = mpu::abs(delta);
    if (abs_delta <= 1e-4 * radian || abs_delta >= 3.0 * radian)
    {
        return std::nullopt;
    }
    const double sign         = delta >= Angle{0.0 * radian} ? 1.0 : -1.0;
    const Length r            = cfg.radius();
    const Length param_a      = r * ral_clothoid_a_ratio();
    Length       ls           = (param_a * param_a) / r;
    Angle        spiral_sweep = (0.5 * ls / r) * radian;
    if (2.0 * spiral_sweep > abs_delta)
    {
        spiral_sweep = 0.5 * abs_delta;
        ls           = 2.0 * r * (spiral_sweep / radian);
    }
    const Angle  arc_sweep       = abs_delta - 2.0 * spiral_sweep;
    const Length lc              = r * (arc_sweep / radian);

    const Curvature     k_signed = (sign * radian) / r;
    const CurvatureRate rate     = k_signed / ls;
    const auto          half_sp  = integrate_clothoid(
        Angle{0.0 * radian}, Curvature{0.0 * curvature_unit}, rate, ls);
    const Length shift_p      = mpu::abs(half_sp.y) - r * (1.0 * mpu::one - cos(spiral_sweep));
    const Length shift_k      = half_sp.x - r * sin(spiral_sweep);
    const Length tangent_dist = (r + shift_p) * tan(0.5 * abs_delta) + shift_k;
    if (tangent_dist >= avail1 || tangent_dist >= avail2)
    {
        return std::nullopt;
    }
    const Direction<LocalTangentFrame> t1{cos(h1), sin(h1), 0.0 * mpu::one};
    const Direction<LocalTangentFrame> t2{cos(h2), sin(h2), 0.0 * mpu::one};
    const Position<LocalTangentFrame>  ts = intersection + t1 * (-tangent_dist);
    const Position<LocalTangentFrame>  st = intersection + t2 * tangent_dist;
    const Position<LocalTangentFrame>  sc =
        ts + integrate_clothoid(h1, Curvature{0.0 * curvature_unit}, rate, ls);
    const Angle                       h_sc     = h1 + 0.5 * k_signed * ls;
    const Angle                       h_cs     = h_sc + k_signed * lc;
    const Length                      r_signed = sign * r;
    const Position<LocalTangentFrame> cs       = sc + Displacement<LocalTangentFrame>{r_signed * (sin(h_cs) - sin(h_sc)), r_signed * (cos(h_sc) - cos(h_cs)), 0.0 * metre};
    const Length                      leg1     = avail1 - tangent_dist;
    const Length                      leg2     = avail2 - tangent_dist;
    return PlanView{
        start, intersection, end, h1, h2, leg1, ls, lc, leg2,
        leg1 + 2.0 * ls + lc + leg2, k_signed,
        ts, sc, cs, st};
}

[[nodiscard]] constexpr PlanSample sample_plan_view(
    const PlanView& plan,
    Length          arc_pos) noexcept
{
    const Length                       zero_len{0.0 * metre};
    const Length                       s = arc_pos < zero_len ? zero_len : (arc_pos > plan.total_len ? plan.total_len : arc_pos);
    const Direction<LocalTangentFrame> t1{cos(plan.hdg_in), sin(plan.hdg_in), 0.0 * mpu::one};
    if (s <= plan.leg_in)
    {
        return {plan.start + t1 * s, plan.hdg_in, Curvature{0.0 * curvature_unit}};
    }
    const CurvatureRate rate = plan.signed_k / plan.clothoid_len;
    const Length        s1   = plan.leg_in + plan.clothoid_len;
    if (s <= s1)
    {
        const Length u = s - plan.leg_in;
        return {
            plan.ts + integrate_clothoid(plan.hdg_in, Curvature{0.0 * curvature_unit}, rate, u),
            plan.hdg_in + 0.5 * rate * u * u,
            rate * u};
    }
    const Length s2   = s1 + plan.arc_len;
    const Angle  h_sc = plan.hdg_in + 0.5 * plan.signed_k * plan.clothoid_len;
    if (s <= s2)
    {
        const Length u   = s - s1;
        const Angle  h   = h_sc + plan.signed_k * u;
        const Length r_s = (1.0 * radian) / plan.signed_k;
        return {
            plan.sc + Displacement<LocalTangentFrame>{r_s * (sin(h) - sin(h_sc)), r_s * (cos(h_sc) - cos(h)), 0.0 * metre},
            h, plan.signed_k};
    }
    const Length s3   = s2 + plan.clothoid_len;
    const Angle  h_cs = h_sc + plan.signed_k * plan.arc_len;
    if (s <= s3)
    {
        const Length u = s - s2;
        return {
            plan.cs + integrate_clothoid(h_cs, plan.signed_k, -rate, u),
            h_cs + plan.signed_k * u - 0.5 * rate * u * u,
            plan.signed_k - rate * u};
    }
    const Direction<LocalTangentFrame> t2{cos(plan.hdg_out), sin(plan.hdg_out), 0.0 * mpu::one};
    return {plan.st + t2 * (s - s3), plan.hdg_out, Curvature{0.0 * curvature_unit}};
}

} // namespace world::alignment
