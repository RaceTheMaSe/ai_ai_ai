#pragma once

#include <cstdint>

namespace world::editor
{

enum class PointerButton : std::uint8_t
{
    None,
    Left,
    Middle,
    Right
};

enum class Key : std::uint8_t
{
    Unknown,
    W,
    A,
    S,
    D,
    Q,
    E,
    Z,
    L,
    C,
    Tab,
    Escape
};

struct Mods
{
    bool shift{false};
    bool ctrl{false};
    bool alt{false};
};

struct PointerEvent
{
    PointerButton button{PointerButton::None};
    bool          pressed{false};
    double        x_px{0.0};
    double        y_px{0.0};
    double        dx_px{0.0};
    double        dy_px{0.0};
    double        view_w_px{1.0};
    double        view_h_px{1.0};
    Mods          mods{};
};

struct KeyEvent
{
    Key  key{Key::Unknown};
    bool pressed{false};
    bool repeat{false};
    Mods mods{};
};

enum class Action : std::uint8_t {
    Undo,
    Redo,
    Cancel,
    ToggleLighting,
    ToggleContours,
    ToggleTool
};

struct ActionBinding
{
    Key    key{Key::Unknown};
    bool   shift{false};
    bool   ctrl{false};
    Action action{Action::Cancel};
};

} // namespace world::editor
