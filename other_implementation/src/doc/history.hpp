#pragma once
#include <cstdint>
#include <memory>
#include <vector>
#include <doc/snapshot.hpp>

namespace doc {

using MergeKey = std::uint64_t;

class Command {
public:
    virtual ~Command() = default;

    virtual void apply(Document& doc, std::vector<DirtySpan>& dirtyOut) = 0;
    virtual void revert(Document& doc, std::vector<DirtySpan>& dirtyOut) = 0;

    virtual MergeKey mergeKey() const noexcept { return 0; }
    virtual bool mergeWith(const Command& newer) noexcept { (void)newer; return false; }
};

class History {
public:
    void execute(
        std::unique_ptr<Command> cmd,
        Document& doc,
        SnapshotStore& store,
        bool gestureOpen);
    bool undo(Document& doc, SnapshotStore& store);
    bool redo(Document& doc, SnapshotStore& store);
    bool discardLast(Document& doc, SnapshotStore& store);

private:
    std::vector<std::unique_ptr<Command>> undoStack_;
    std::vector<std::unique_ptr<Command>> redoStack_;
    bool previousGestureOpen_ = false;
};

} // namespace doc
