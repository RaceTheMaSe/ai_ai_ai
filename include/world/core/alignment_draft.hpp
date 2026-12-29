#pragma once

#include "world/core/plan_view.hpp"
#include <vector>

namespace world::alignment {

struct AlignmentState {
    Position<LocalTangentFrame> start{};
    Position<LocalTangentFrame> intersection{};
    Position<LocalTangentFrame> end{};
    AlignmentConfig cfg{};
};

struct AlignmentDraftSession {
    AlignmentState committed{};
    PlanView valid_plan{};
    bool dragging{false};
    bool clamped_overdrag{false};
    std::vector<AlignmentState> undo_stack{};
    std::vector<AlignmentState> redo_stack{};
    void begin_drag() noexcept {
        dragging = true;
        clamped_overdrag = false;
    }

    void drag_intersection(Position<LocalTangentFrame> candidate) noexcept {
        if (!dragging) {
            return;
        }
        if (const auto fit = build_plan_view(
                committed.start, candidate, committed.end, committed.cfg)) {
            valid_plan = *fit;
            clamped_overdrag = false;
        } else {
            clamped_overdrag = true;
        }
    }

    void cancel() noexcept {
        dragging = false;
        clamped_overdrag = false;
        if (const auto restore = build_plan_view(
                committed.start, committed.intersection, committed.end, committed.cfg)) {
            valid_plan = *restore;
        }
    }
    bool commit() {
        if (!dragging) {
            return false;
        }
        dragging = false;
        clamped_overdrag = false;
        undo_stack.push_back(committed);
        redo_stack.clear();
        committed.intersection = valid_plan.intersection;
        return true;
    }

    bool undo() {
        if (undo_stack.empty()) {
            return false;
        }
        redo_stack.push_back(committed);
        committed = undo_stack.back();
        undo_stack.pop_back();
        if (const auto fit = build_plan_view(
                committed.start, committed.intersection, committed.end, committed.cfg)) {
            valid_plan = *fit;
        }
        return true;
    }

    bool redo() {
        if (redo_stack.empty()) {
            return false;
        }
        undo_stack.push_back(committed);
        committed = redo_stack.back();
        redo_stack.pop_back();
        if (const auto fit = build_plan_view(
                committed.start, committed.intersection, committed.end, committed.cfg)) {
            valid_plan = *fit;
        }
        return true;
    }
};

} // namespace world::alignment
