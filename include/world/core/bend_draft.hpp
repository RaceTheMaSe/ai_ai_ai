#pragma once

#include "world/core/single_bend.hpp"

#include <vector>

namespace world::bend
{

struct BendState
{
    Position<LocalTangentFrame> start{};
    Position<LocalTangentFrame> pi{};
    Position<LocalTangentFrame> end{};
    BendConfig                  cfg{};
};

struct BendDraftSession
{
    BendState              committed{};
    SingleBend             valid_bend{};
    bool                   dragging{false};
    bool                   clamped_overdrag{false};
    std::vector<BendState> undo_stack{};
    std::vector<BendState> redo_stack{};

    void begin_drag() noexcept
    {
        dragging         = true;
        clamped_overdrag = false;
    }

    // Clamps to the last valid bend when over-dragged instead of blinking out.
    void drag_pi(Position<LocalTangentFrame> candidate_pi) noexcept
    {
        if (!dragging)
        {
            return;
        }
        if (const auto fit = build_single_bend(
                committed.start, candidate_pi, committed.end, committed.cfg))
        {
            valid_bend       = *fit;
            clamped_overdrag = false;
        }
        else
        {
            clamped_overdrag = true;
        }
    }

    void cancel() noexcept
    {
        dragging         = false;
        clamped_overdrag = false;
        if (const auto restore = build_single_bend(
                committed.start, committed.pi, committed.end, committed.cfg))
        {
            valid_bend = *restore;
        }
    }

    bool commit()
    {
        if (!dragging)
        {
            return false;
        }
        dragging         = false;
        clamped_overdrag = false;
        undo_stack.push_back(committed);
        redo_stack.clear();
        committed.pi = valid_bend.pi;
        return true;
    }

    bool undo()
    {
        if (undo_stack.empty())
        {
            return false;
        }
        redo_stack.push_back(committed);
        committed = undo_stack.back();
        undo_stack.pop_back();
        if (const auto fit = build_single_bend(
                committed.start, committed.pi, committed.end, committed.cfg))
        {
            valid_bend = *fit;
        }
        return true;
    }

    bool redo()
    {
        if (redo_stack.empty())
        {
            return false;
        }
        undo_stack.push_back(committed);
        committed = redo_stack.back();
        redo_stack.pop_back();
        if (const auto fit = build_single_bend(
                committed.start, committed.pi, committed.end, committed.cfg))
        {
            valid_bend = *fit;
        }
        return true;
    }
};

} // namespace world::bend
