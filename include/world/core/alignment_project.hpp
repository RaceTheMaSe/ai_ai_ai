#pragma once

#include "world/core/plan_view.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace world::alignment {

namespace detail {

inline void eval_fresnel_moments(
    double b,
    std::array<double, 7>& x_mom,
    std::array<double, 7>& y_mom
) noexcept {
    if (std::abs(b) <= 1e-2) {
        const double b2 = b * b;
        const double b4 = b2 * b2;
        for (int k = 0; k <= 6; ++k) {
            x_mom[k] = 1.0 / (k + 1)
                     - 0.5 * b2 / (k + 3)
                     + (b4 / 24.0) / (k + 5)
                     - (b4 * b2 / 720.0) / (k + 7);
            y_mom[k] = b / (k + 2)
                     - (b * b2 / 6.0) / (k + 4)
                     + (b * b4 / 120.0) / (k + 6);
        }
        return;
    }
    const double cb = std::cos(b);
    const double sb = std::sin(b);
    x_mom[0] = sb / b;
    y_mom[0] = (1.0 - cb) / b;
    for (int k = 1; k <= 6; ++k) {
        x_mom[k] = (sb - static_cast<double>(k) * y_mom[k - 1]) / b;
        y_mom[k] = (-cb + static_cast<double>(k) * x_mom[k - 1]) / b;
    }
}
[[nodiscard]] inline std::pair<double, double> eval_unit_fresnel(
    double a,
    double b
) noexcept {
    if (std::abs(a) <= 1e-2) {
        std::array<double, 7> x_mom{};
        std::array<double, 7> y_mom{};
        eval_fresnel_moments(b, x_mom, y_mom);
        const double h = 0.5 * a;
        const double h2 = 0.5 * h * h;
        const double h3 = (h * h * h) / 6.0;
        return {
            (x_mom[0] - h2 * x_mom[4]) - (h * y_mom[2] - h3 * y_mom[6]),
            (y_mom[0] - h2 * y_mom[4]) + (h * x_mom[2] - h3 * x_mom[6])
        };
    }
    const auto d = integrate_clothoid(
        Angle{0.0 * radian},
        Curvature{b * curvature_unit},
        CurvatureRate{a * curvature_rate_unit},
        Length{1.0 * metre}
    );
    return {d.x.numerical_value_in(metre), d.y.numerical_value_in(metre)};
}

} // namespace detail
struct PlanProjection {
    Length arc_pos{0.0 * metre};
    Length signed_lateral{0.0 * metre}; // + left, - right
    Length distance{0.0 * metre};
    PlanSample sample{};
};

// Safeguarded Newton-Raphson projection onto PlanView with evolute clamp.
// Approximation: 16-sample coarse seed followed by up to 12 bracketed steps.
[[nodiscard]] inline PlanProjection project_onto_plan(
    const PlanView& plan,
    Length x,
    Length y,
    Length seed_arc = Length{-1.0 * metre}
) noexcept {
    const Length zero_len{0.0 * metre};
    Length s = zero_len;
    if (seed_arc >= zero_len && seed_arc <= plan.total_len) {
        s = seed_arc;
    } else {
        constexpr int coarse = 16;
        Area best_d2{1e18 * (metre * metre)};
        for (int i = 0; i <= coarse; ++i) {
            const Length cand = plan.total_len * (static_cast<double>(i) / coarse);
            const PlanSample pt = sample_plan_view(plan, cand);
            const Length dx = x - pt.pos.x;
            const Length dy = y - pt.pos.y;
            const Area d2 = dx * dx + dy * dy;
            if (d2 < best_d2) {
                best_d2 = d2;
                s = cand;
            }
        }
    }
    Length lo = zero_len;
    Length hi = plan.total_len;
    for (int iter = 0; iter < 12; ++iter) {
        const PlanSample smp = sample_plan_view(plan, s);
        const Dimensionless tx = cos(smp.heading);
        const Dimensionless ty = sin(smp.heading);
        const Length dx = x - smp.pos.x;
        const Length dy = y - smp.pos.y;
        const Length residual = dx * tx + dy * ty;
        if (mpu::abs(residual) < Length{1e-7 * metre}) {
            break;
        }
        if (residual > zero_len) {
            lo = s;
        } else {
            hi = s;
        }
        const Length lat = -ty * dx + tx * dy;
        const double kt = ((smp.curvature * lat) / radian).numerical_value_in(mpu::one);
        const double denom = std::max(0.05, 1.0 - kt);
        Length next = s + residual / denom;
        if (next <= lo || next >= hi) {
            next = 0.5 * (lo + hi);
        }
        if (mpu::abs(next - s) < Length{1e-7 * metre}) {
            s = next;
            break;
        }
        s = next;
    }

    const PlanSample final_pt = sample_plan_view(plan, s);
    const Length dx = x - final_pt.pos.x;
    const Length dy = y - final_pt.pos.y;
    const Length lat = -sin(final_pt.heading) * dx + cos(final_pt.heading) * dy;
    return {s, lat, mpu::hypot(dx, dy), final_pt};
}

} // namespace world::alignment
