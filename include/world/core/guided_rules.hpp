#pragma once

#include "world/core/alignment_config.hpp"
#include "world/core/registry.hpp"

#include <optional>
#include <string_view>

namespace world::alignment
{

using world::registry::Constant;

inline constexpr Constant<Length> ral_min_radius_ekl3{
    260.0 * metre, "alignment", "ral_min_radius_ekl3",
    "Minimum horizontal curve radius for RAL 2012 EKL 3 (80 km/h)"};
inline constexpr Constant<Grade> ral_min_runoff_edge_grade{
    0.001 * mpu::one, "cross_section", "ral_min_runoff_edge_grade",
    "Minimum relative edge gradient (1 permille) preventing flat water traps (RAL 2012)"};

enum class RuleKind
{
    MinRadius,
    MinRunoffEdgeGrade
};

struct GuidedBadge
{
    RuleKind         kind{};
    std::string_view label{};
};

[[nodiscard]] constexpr std::optional<GuidedBadge> check_min_radius(
    const AlignmentConfig& cfg) noexcept
{
    if (cfg.radius() < ral_min_radius_ekl3())
    {
        return GuidedBadge{RuleKind::MinRadius, "Radius below RAL EKL 3 target"};
    }
    return std::nullopt;
}

[[nodiscard]] constexpr std::optional<GuidedBadge> check_runoff_edge_grade(
    Grade runoff_edge_grade) noexcept
{
    if (mpu::abs(runoff_edge_grade) < ral_min_runoff_edge_grade())
    {
        return GuidedBadge{RuleKind::MinRunoffEdgeGrade, "Runoff edge grade below 1 permille"};
    }
    return std::nullopt;
}

// Non-blocking one-click fixes adjusting only the offending quantity.
constexpr void apply_min_radius_fix(AlignmentConfig& cfg) noexcept
{
    cfg.radius.set(ral_min_radius_ekl3());
}

[[nodiscard]] constexpr Grade apply_runoff_edge_grade_fix(
    Grade current_edge_grade) noexcept
{
    const Grade min_g = ral_min_runoff_edge_grade();
    return current_edge_grade < Grade{0.0 * mpu::one} ? -min_g : min_g;
}

} // namespace world::alignment
