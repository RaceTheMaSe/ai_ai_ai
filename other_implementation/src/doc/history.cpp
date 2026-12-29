#include <doc/history.hpp>

#include <utility>
#include <vector>

namespace doc {

void History::execute(
    std::unique_ptr<Command> cmd,
    Document& doc,
    SnapshotStore& store,
    bool gestureOpen)
{
    if (!cmd) return;

    std::vector<DirtySpan> dirty;
    cmd->apply(doc, dirty);

    const bool canMerge =
        gestureOpen &&
        previousGestureOpen_ &&
        !undoStack_.empty() &&
        cmd->mergeKey() != 0 &&
        undoStack_.back()->mergeKey() == cmd->mergeKey() &&
        undoStack_.back()->mergeWith(*cmd);

    if (!canMerge) {
        undoStack_.push_back(std::move(cmd));
    }
    redoStack_.clear();
    previousGestureOpen_ = gestureOpen;

    store.publish(doc.buildSnapshot(std::move(dirty)));
}

bool History::undo(Document& doc, SnapshotStore& store) {
    previousGestureOpen_ = false;
    if (undoStack_.empty()) return false;

    std::unique_ptr<Command> cmd = std::move(undoStack_.back());
    undoStack_.pop_back();

    std::vector<DirtySpan> dirty;
    cmd->revert(doc, dirty);
    redoStack_.push_back(std::move(cmd));

    store.publish(doc.buildSnapshot(std::move(dirty)));
    return true;
}

bool History::redo(Document& doc, SnapshotStore& store) {
    previousGestureOpen_ = false;
    if (redoStack_.empty()) return false;

    std::unique_ptr<Command> cmd = std::move(redoStack_.back());
    redoStack_.pop_back();

    std::vector<DirtySpan> dirty;
    cmd->apply(doc, dirty);
    undoStack_.push_back(std::move(cmd));

    store.publish(doc.buildSnapshot(std::move(dirty)));
    return true;
}

bool History::discardLast(Document& doc, SnapshotStore& store) {
    previousGestureOpen_ = false;
    if (undoStack_.empty()) return false;

    std::unique_ptr<Command> cmd = std::move(undoStack_.back());
    undoStack_.pop_back();

    std::vector<DirtySpan> dirty;
    cmd->revert(doc, dirty);

    store.publish(doc.buildSnapshot(std::move(dirty)));
    return true;
}

} // namespace doc
