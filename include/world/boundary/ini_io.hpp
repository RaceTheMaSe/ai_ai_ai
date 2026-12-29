#pragma once

#include "world/core/registry.hpp"
#include "world/core/units.hpp"

#include <charconv>
#include <cstdio>
#include <istream>
#include <ostream>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace world::boundary
{

using namespace world::units;
using world::registry::Setting;

namespace detail
{

[[nodiscard]] inline std::string_view trim_ws(std::string_view sv) noexcept
{
    while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t' || sv.front() == '\r'))
    {
        sv.remove_prefix(1);
    }
    while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t' || sv.back() == '\r'))
    {
        sv.remove_suffix(1);
    }
    return sv;
}

[[nodiscard]] inline std::string_view strip_comment(std::string_view line) noexcept
{
    if (const auto p = line.find("//"); p != std::string_view::npos)
    {
        line = line.substr(0, p);
    }
    return trim_ws(line);
}

[[nodiscard]] inline bool parse_scalar(std::string_view raw, double& out) noexcept
{
    raw = trim_ws(raw);
    if (raw.empty())
    {
        return false;
    }
    std::string buf(raw);
    for (char& ch : buf)
    {
        if (ch == ',')
        {
            ch = '.';
        }
    }
    const auto [ptr, ec] = std::from_chars(buf.data(), buf.data() + buf.size(), out);
    return ec == std::errc{} && ptr == buf.data() + buf.size();
}

template <typename T>
[[nodiscard]] inline std::string format_setting_qty(T q)
{
    char buf[64]{};
    if constexpr (std::is_same_v<T, Length>)
    {
        std::snprintf(buf, sizeof(buf), "%.6g m", q.numerical_value_in(metre));
    }
    else if constexpr (std::is_same_v<T, Angle>)
    {
        std::snprintf(buf, sizeof(buf), "%.6g rad", q.numerical_value_in(radian));
    }
    else if constexpr (std::is_same_v<T, Speed>)
    {
        std::snprintf(buf, sizeof(buf), "%.6g m/s", q.numerical_value_in(metre / second));
    }
    else if constexpr (std::is_same_v<T, Pressure>)
    {
        std::snprintf(buf, sizeof(buf), "%.6g Pa", q.numerical_value_in(pascal));
    }
    else
    {
        std::snprintf(buf, sizeof(buf), "%.6g", q.numerical_value_in(mpu::one));
    }
    return std::string(buf);
}

template <typename T>
[[nodiscard]] inline bool parse_setting_qty(std::string_view text, T& out) noexcept
{
    text              = trim_ws(text);
    std::size_t split = 0;
    while (split < text.size() && text[split] != ' ' && text[split] != '\t')
    {
        ++split;
    }
    double val = 0.0;
    if (!parse_scalar(text.substr(0, split), val))
    {
        return false;
    }
    const std::string_view unit = trim_ws(text.substr(split));
    if constexpr (std::is_same_v<T, Length>)
    {
        if (!unit.empty() && unit != "m")
        {
            return false;
        }
        out = Length{val * metre};
    }
    else if constexpr (std::is_same_v<T, Angle>)
    {
        if (!unit.empty() && unit != "rad")
        {
            return false;
        }
        out = Angle{val * radian};
    }
    else if constexpr (std::is_same_v<T, Speed>)
    {
        if (unit == "km/h")
        {
            out = Speed{(val / 3.6) * (metre / second)};
            return true;
        }
        if (!unit.empty() && unit != "m/s")
        {
            return false;
        }
        out = Speed{val * (metre / second)};
    }
    else if constexpr (std::is_same_v<T, Pressure>)
    {
        if (!unit.empty() && unit != "Pa")
        {
            return false;
        }
        out = Pressure{val * pascal};
    }
    else
    {
        if (unit == "%")
        {
            out = Dimensionless{(val * 0.01) * mpu::one};
            return true;
        }
        if (!unit.empty() && unit != "1")
        {
            return false;
        }
        out = Dimensionless{val * mpu::one};
    }
    return true;
}

} // namespace detail

// Type-erased binding built strictly at the boundary over Setting<T> members.
struct IniField
{
    std::string_view category{};
    std::string_view name{};
    std::string_view description{};
    bool (*is_pinned)(const void*) noexcept {nullptr};
    std::string (*format_val)(const void*){nullptr};
    std::string (*format_bounds)(const void*){nullptr};
    bool (*apply_text)(void*, std::string_view) noexcept {nullptr};
    void* target{nullptr};
};

template <typename T>
[[nodiscard]] inline IniField bind_setting(Setting<T>& s) noexcept
{
    return {
        s.category,
        s.name,
        s.description,
        [](const void* p) noexcept {
            return static_cast<const Setting<T>*>(p)->pinned;
        },
        [](const void* p) {
            return detail::format_setting_qty(static_cast<const Setting<T>*>(p)->val);
        },
        [](const void* p) {
            const auto* st = static_cast<const Setting<T>*>(p);
            return "[" + detail::format_setting_qty(st->min_val) + " .. " + detail::format_setting_qty(st->max_val) + "]";
        },
        [](void* p, std::string_view txt) noexcept {
            T parsed{};
            if (!detail::parse_setting_qty(txt, parsed))
            {
                return false;
            }
            static_cast<Setting<T>*>(p)->set(parsed);
            return true;
        },
        &s};
}

// Writes only user-pinned overrides (sparse mode) with self-documenting // comments.
inline void write_sparse_ini(
    std::ostream&                out,
    std::string_view             base_preset,
    const std::vector<IniField>& fields)
{
    if (!base_preset.empty())
    {
        out << "[preset]\nbase = " << base_preset << "\n";
    }
    std::string_view open_cat{};
    for (const auto& f : fields)
    {
        if (!f.is_pinned(f.target))
        {
            continue;
        }
        if (f.category != open_cat)
        {
            out << "\n[" << f.category << "]\n";
            open_cat = f.category;
        }
        out << "// " << f.description << " " << f.format_bounds(f.target) << "\n";
        out << f.name << " = " << f.format_val(f.target) << "\n";
    }
}

struct IniLoadReport
{
    std::string              base_preset{};
    std::vector<std::string> unknown_keys{};
};

[[nodiscard]] inline IniLoadReport read_sparse_ini(
    std::istream&                in,
    const std::vector<IniField>& fields)
{
    IniLoadReport report{};
    std::string   line{};
    std::string   section{};
    while (std::getline(in, line))
    {
        const std::string_view clean = detail::strip_comment(line);
        if (clean.empty())
        {
            continue;
        }
        if (clean.front() == '[' && clean.back() == ']')
        {
            section = std::string(detail::trim_ws(clean.substr(1, clean.size() - 2)));
            continue;
        }
        const auto eq = clean.find('=');
        if (eq == std::string_view::npos)
        {
            continue;
        }
        const std::string_view key = detail::trim_ws(clean.substr(0, eq));
        const std::string_view val = detail::trim_ws(clean.substr(eq + 1));
        if (section == "preset" && key == "base")
        {
            report.base_preset = std::string(val);
            continue;
        }
        bool matched = false;
        for (const auto& f : fields)
        {
            if (f.category == section && f.name == key)
            {
                matched = f.apply_text(f.target, val);
                break;
            }
        }
        if (!matched)
        {
            report.unknown_keys.push_back(section + "." + std::string(key));
        }
    }
    return report;
}

} // namespace world::boundary
