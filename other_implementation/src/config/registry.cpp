#include <config/registry.hpp>

#include <charconv>
#include <fstream>
#include <iomanip>
#include <locale>
#include <sstream>
#include <string>
#include <type_traits>

namespace config {
namespace {

using mp_units::one;
using mp_units::angular::radian;
using mp_units::si::metre;

std::string trim(std::string_view sv) {
    while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t' || sv.front() == '\r')) {
        sv.remove_prefix(1);
    }
    while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t' || sv.back() == '\r')) {
        sv.remove_suffix(1);
    }
    return std::string(sv);
}
template <typename T>
std::string formatSettingValue(T v) {
    std::ostringstream oss;
    oss.imbue(std::locale::classic());
    if constexpr (std::is_same_v<T, bool>) {
        return v ? "true" : "false";
    } else if constexpr (std::is_same_v<T, std::uint32_t>) {
        oss << "0x" << std::hex << std::setw(8) << std::setfill('0') << v;
        return oss.str();
    } else if constexpr (std::is_same_v<T, units::Length>) {
        oss << (v / (1.0 * metre)).numerical_value_in(one);
        return oss.str();
    } else if constexpr (std::is_same_v<T, units::Angle>) {
        oss << (v / radian).numerical_value_in(one);
        return oss.str();
    } else if constexpr (std::is_same_v<T, units::Curvature>) {
        oss << (v / (radian / metre)).numerical_value_in(one);
        return oss.str();
    } else if constexpr (std::is_same_v<T, units::CurvatureRate>) {
        oss << (v / (radian / (metre * metre))).numerical_value_in(one);
        return oss.str();
    } else {
        oss << v;
        return oss.str();
    }
}
template <typename T>
bool parseSettingValue(std::string_view raw, T& out) {
    const std::string text = trim(raw);
    if (text.empty()) return false;
    if constexpr (std::is_same_v<T, bool>) {
        if (text == "true" || text == "1") { out = true; return true; }
        if (text == "false" || text == "0") { out = false; return true; }
        return false;
    } else if constexpr (std::is_same_v<T, std::uint32_t>) {
        const bool isHex =
            text.size() > 2 && text[0] == '0' && (text[1] == 'x' || text[1] == 'X');
        const char* first = isHex ? (text.data() + 2) : text.data();
        const char* last = text.data() + text.size();
        std::uint32_t parsed = 0;
        const auto res = std::from_chars(first, last, parsed, isHex ? 16 : 10);
        if (res.ec != std::errc{} || res.ptr != last) return false;
        out = parsed;
        return true;
    } else {
        std::istringstream iss(text);
        iss.imbue(std::locale::classic());
        if constexpr (std::is_same_v<T, int>) {
            int parsed = 0;
            iss >> parsed;
            if (!iss || !iss.eof()) return false;
            out = parsed;
            return true;
        } else {
            double num = 0.0;
            iss >> num;
            if (!iss || !iss.eof()) return false;
            if constexpr (std::is_same_v<T, units::Length>) {
                out = num * metre;
            } else if constexpr (std::is_same_v<T, units::Angle>) {
                out = num * radian;
            } else if constexpr (std::is_same_v<T, units::Curvature>) {
                out = num * (radian / metre);
            } else if constexpr (std::is_same_v<T, units::CurvatureRate>) {
                out = num * (radian / (metre * metre));
            } else {
                out = num;
            }
            return true;
        }
    }
}

} // namespace
ColorSection::ColorSection(std::vector<SettingRef>& r)
    : line(r, 0xebebebffu, 0u, 0xffffffffu, "colors", "line",
           "Straight segment (Gerade / <line>) RGBA"),
      arc(r, 0x5ae182ffu, 0u, 0xffffffffu, "colors", "arc",
          "Circular arc (Kreisbogen / <arc>) RGBA"),
      clothoid(r, 0xff9b32ffu, 0u, 0xffffffffu, "colors", "clothoid",
               "Euler spiral / clothoid (Klotoide / <spiral>) RGBA"),
      controlPolygon(r, 0x7d7d7db4u, 0u, 0xffffffffu, "colors", "control_polygon",
                     "Valid PI control polygon leg RGBA"),
      controlError(r, 0xff5555e0u, 0u, 0xffffffffu, "colors", "control_error",
                   "Invalid/overlapping PI control leg RGBA"),
      vertexFree(r, 0x64dc78ffu, 0u, 0xffffffffu, "colors", "vertex_free",
                 "Unlocked PI corner marker RGBA"),
      vertexLocked(r, 0xffc83cffu, 0u, 0xffffffffu, "colors", "vertex_locked",
                   "Locked PI corner marker RGBA"),
      combNormal(r, 0x50beff88u, 0u, 0xffffffffu, "colors", "comb_normal",
                 "Curvature comb whisker (Krümmungsband) RGBA"),
      combClamped(r, 0xff6e6eaau, 0u, 0xffffffffu, "colors", "comb_clamped",
                  "Radius-clamped curvature comb whisker RGBA"),
      hoverHighlight(r, 0xffe866ffu, 0u, 0xffffffffu, "colors", "hover_highlight",
                     "Hovered vertex or alignment sample RGBA"),
      rawReference(r, 0xb478dc88u, 0u, 0xffffffffu, "colors", "raw_reference",
                   "Imported raw reference polyline RGBA"),
      gridAxis(r, 0x7391b999u, 0u, 0xffffffffu, "colors", "grid_axis",
               "Origin axis (E = 0 / N = 0) grid line RGBA"),
      gridMajor(r, 0x555a6688u, 0u, 0xffffffffu, "colors", "grid_major",
                "Major grid line RGBA"),
      gridMinor(r, 0x373a4266u, 0u, 0xffffffffu, "colors", "grid_minor",
                "Minor grid line RGBA") {}

CombSection::CombSection(std::vector<SettingRef>& r)
    : enabled(r, true, false, true, "comb", "enabled",
              "Draw curvature comb whiskers along compiled elements"),
      scale(r, 1500.0 * metre, 50.0 * metre, 20000.0 * metre, "comb", "scale",
            "Lateral offset at 1 rad/m curvature [m]"),
      maxRadiusFraction(r, 0.85, 0.0, 1.0, "comb", "max_radius_fraction",
                        "Clamp whisker length to fraction of 1/|kappa| (0 = off)"),
      samplesPerElement(r, 24, 4, 128, "comb", "samples_per_element",
                        "Subdivisions per compiled horizontal element") {}

ViewportSection::ViewportSection(std::vector<SettingRef>& r)
    : minGridSpacingPx(r, 28.0, 8.0, 200.0, "viewport", "min_grid_spacing_px",
                       "Minimum screen spacing before stepping up decade [px]"),
      vertexPickPx(r, 10.0, 2.0, 40.0, "viewport", "vertex_pick_px",
                   "Screen radius for hovering/selecting PI vertices [px]"),
      curvePickPx(r, 8.0, 2.0, 40.0, "viewport", "curve_pick_px",
                  "Screen radius for hovering/selecting curve points [px]"),
      dotRadiusPx(r, 5.0, 2.0, 20.0, "viewport", "dot_radius_px",
                  "Half-size of PI and hover diamond markers [px]"),
      defaultRadius(r, 80.0 * metre, 5.0 * metre, 5000.0 * metre,
                    "viewport", "default_radius_m",
                    "Default circular radius R for new PI corners [m]"),
      defaultClothoid(r, 40.0 * metre, 0.0 * metre, 2000.0 * metre,
                      "viewport", "default_clothoid_m",
                      "Default clothoid parameter A for new PI corners [m]") {}

SettingsRegistry::SettingsRegistry()
    : colors(entries_),
      comb(entries_),
      viewport(entries_) {}
std::vector<ConstSettingRef> SettingsRegistry::entries() const {
    std::vector<ConstSettingRef> out;
    out.reserve(entries_.size());
    for (const SettingRef& ref : entries_) {
        std::visit([&out](auto* ptr) {
            using PtrT = std::remove_pointer_t<decltype(ptr)>;
            out.push_back(static_cast<const PtrT*>(ptr));
        }, ref);
    }
    return out;
}

void SettingsRegistry::resetAll() noexcept {
    for (SettingRef& ref : entries_) {
        std::visit([](auto* ptr) { ptr->reset(); }, ref);
    }
}

bool SettingsRegistry::loadIni(const std::filesystem::path& filePath) {
    std::ifstream in(filePath);
    if (!in) return false;

    std::string section;
    std::string line;
    while (std::getline(in, line)) {
        const auto commentPos = line.find_first_of(";#");
        if (commentPos != std::string::npos) {
            line.erase(commentPos);
        }
        const std::string clean = trim(line);
        if (clean.empty()) continue;
        if (clean.front() == '[' && clean.back() == ']') {
            section = trim(std::string_view(clean).substr(1, clean.size() - 2));
            continue;
        }
        const auto eqPos = clean.find('=');
        if (eqPos == std::string::npos) continue;

        const std::string key = trim(std::string_view(clean).substr(0, eqPos));
        const std::string valText = trim(std::string_view(clean).substr(eqPos + 1));

        for (SettingRef& ref : entries_) {
            std::visit([&](auto* ptr) {
                if (ptr->category != section || ptr->name != key) return;
                using ValueT = decltype(ptr->val);
                ValueT parsed{};
                if (parseSettingValue(valText, parsed)) {
                    ptr->set(parsed);
                }
            }, ref);
        }
    }
    return true;
}

bool SettingsRegistry::saveIni(const std::filesystem::path& filePath, bool pinnedOnly) const {
    std::ofstream out(filePath);
    if (!out) return false;

    std::string activeSection;
    for (const ConstSettingRef& ref : entries()) {
        std::visit([&](const auto* ptr) {
            if (pinnedOnly && !ptr->pinned) return;
            if (ptr->category != activeSection) {
                if (!activeSection.empty()) out << '\n';
                activeSection = std::string(ptr->category);
                out << '[' << activeSection << "]\n";
            }
            out << "# " << ptr->description << '\n'
                << ptr->name << " = " << formatSettingValue(ptr->val) << '\n';
        }, ref);
    }
    return static_cast<bool>(out);
}

} // namespace config
