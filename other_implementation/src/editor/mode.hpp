#pragma once
#include <cstdint>

namespace editor {

enum class Tool : std::uint8_t {
    Select,
    Insert,
    Delete
};

enum class Action : std::uint8_t {
    Undo,
    Redo,
    DeleteSelected,
    ToggleLockSelected,
    Cancel,
    ToolSelect,
    ToolInsert,
    ToolDelete
};

} // namespace editor
