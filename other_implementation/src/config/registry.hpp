#pragma once
#include <cstdint>
#include <filesystem>
#include <string_view>
#include <units/quantity.hpp>
#include <variant>
#include <vector>

namespace config
{

// Compile-time immutable engineering invariant with self-documenting metadata.
// Equivalent domain role: fixed design-rule constant (German: "Festwert").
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
struct Setting;

// Closed set of POD and mp-units quantity setting pointers enumerated by loops.
using SettingRef = std::variant<
    Setting<bool>*,
    Setting<int>*,
    Setting<double>*,
    Setting<std::uint32_t>*,
    Setting<units::Length>*,
    Setting<units::Angle>*,
    Setting<units::Curvature>*,
    Setting<units::CurvatureRate>*>;

using ConstSettingRef = std::variant<
    const Setting<bool>*,
    const Setting<int>*,
    const Setting<double>*,
    const Setting<std::uint32_t>*,
    const Setting<units::Length>*,
    const Setting<units::Angle>*,
    const Setting<units::Curvature>*,
    const Setting<units::CurvatureRate>*>;

// Runtime-adjustable parameter bounded to [min_val, max_val] and mapped to one
// INI [category] key = value entry. Passing a registrar list registers `this`
// once at construction time so no manual enumeration list is maintained.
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

    Setting(
        std::vector<SettingRef>& registry,
        T                        initial,
        T                        minV,
        T                        maxV,
        std::string_view         cat,
        std::string_view         key,
        std::string_view         desc) : val(initial),
                                 default_val(initial),
                                 min_val(minV),
                                 max_val(maxV),
                                 category(cat),
                                 name(key),
                                 description(desc)
    {
        registry.push_back(this);
    }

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

// Packed 0xRRGGBBAA color palette for horizontal alignment elements
// (OpenDRIVE <geometry>; German RAL/RAA: "Lageplan-Elemente") and overlays.
struct ColorSection
{
    explicit ColorSection(std::vector<SettingRef>& r);

    Setting<std::uint32_t> line;
    Setting<std::uint32_t> arc;
    Setting<std::uint32_t> clothoid;
    Setting<std::uint32_t> controlPolygon;
    Setting<std::uint32_t> controlError;
    Setting<std::uint32_t> vertexFree;
    Setting<std::uint32_t> vertexLocked;
    Setting<std::uint32_t> combNormal;
    Setting<std::uint32_t> combClamped;
    Setting<std::uint32_t> hoverHighlight;
    Setting<std::uint32_t> rawReference;
    Setting<std::uint32_t> gridAxis;
    Setting<std::uint32_t> gridMajor;
    Setting<std::uint32_t> gridMinor;
};

// Curvature comb (German: "Krümmungsband") and tessellation settings.
struct CombSection
{
    explicit CombSection(std::vector<SettingRef>& r);

    Setting<bool>          enabled;
    Setting<units::Length> scale;             // Lateral offset at 1 rad/m curvature [m]
    Setting<double>        maxRadiusFraction; // Fraction of 1/|kappa| (0 = unclamped)
    Setting<int>           samplesPerElement;
};

// Adaptive multi-resolution grid, default PI parameters, and screen tolerances.
struct ViewportSection
{
    explicit ViewportSection(std::vector<SettingRef>& r);

    Setting<double>        minGridSpacingPx;
    Setting<double>        vertexPickPx;
    Setting<double>        curvePickPx;
    Setting<double>        dotRadiusPx;
    Setting<units::Length> defaultRadius;   // Default PI radius R [m]
    Setting<units::Length> defaultClothoid; // Default PI clothoid parameter A [m]
};

// Central registry owning all INI sections and their self-registered pointer list.
// Non-copyable and non-movable so stored member pointers stay valid for lifetime.
class SettingsRegistry
{
public:
    SettingsRegistry();
    SettingsRegistry(const SettingsRegistry&)            = delete;
    SettingsRegistry& operator=(const SettingsRegistry&) = delete;
    SettingsRegistry(SettingsRegistry&&)                 = delete;
    SettingsRegistry& operator=(SettingsRegistry&&)      = delete;

    std::vector<SettingRef>& entries() noexcept { return entries_; }

    std::vector<ConstSettingRef> entries() const;

    void resetAll() noexcept;
    bool loadIni(const std::filesystem::path& filePath);
    bool saveIni(const std::filesystem::path& filePath, bool pinnedOnly = false) const;

private:
    // order matters for constructor - before sections declared below!
    std::vector<SettingRef> entries_;

public:
    ColorSection    colors;
    CombSection     comb;
    ViewportSection viewport;
};

} // namespace config
