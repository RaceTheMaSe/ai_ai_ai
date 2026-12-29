#pragma once

#include "units.hpp"

#include <string_view>

namespace world::registry
{

using namespace world::units;

template <typename T>
struct Constant
{
    T                val;
    std::string_view category;
    std::string_view name;
    std::string_view description;

    constexpr T operator()() const noexcept { return val; }
};

template <typename T>
struct Setting
{
    T                val;
    T                default_val;
    T                min_val;
    T                max_val;
    std::string_view category;
    std::string_view name;
    std::string_view description;
    bool             pinned = false;

    constexpr T operator()() const noexcept { return val; }

    constexpr void set(T next) noexcept
    {
        val    = next < min_val ? min_val : (next > max_val ? max_val : next);
        pinned = true;
    }

    constexpr void reset() noexcept
    {
        val    = default_val;
        pinned = false;
    }
};

} // namespace world::registry
