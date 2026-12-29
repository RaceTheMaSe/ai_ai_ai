#pragma once
#include <cstddef>
#include <optional>
#include <vector>

#include <chain2d/chain.hpp>
#include <chain2d/vertex.hpp>
#include <doc/history.hpp>
#include <doc/snapshot.hpp>
#include <editor/mode.hpp>
#include <geom/point.hpp>
#include <units/quantity.hpp>

namespace editor {

struct Selection {
    doc::CorridorId corridorId = 0;
    std::optional<chain2d::VertexId> vertexId{};
};

struct OverlayView {
    std::vector<chain2d::VertexId> vertexIds;
    std::vector<geom::Point2> controlPolygon;
    std::vector<bool> lockedFlags;
    std::vector<chain2d::Issue> issues;
};

class Session {
public:
    Session(doc::Document& document, doc::SnapshotStore& store, doc::History& history);

    std::optional<Selection> pick(
        geom::Point2 cursor,
        units::Length vertexRadius,
        units::Length curveRadius);

    bool beginVertexDrag(geom::Point2 cursor, units::Length vertexRadius);
    void updateVertexDrag(geom::Point2 cursor);
    void endVertexDrag() noexcept;

    bool setSelectedRadius(units::Length radius);
    bool setSelectedParameter(units::Length parameter);
    bool setSelectedLocked(bool locked);
    bool setSelectedTransitionMode(chain2d::TransitionMode mode);

    std::optional<chain2d::VertexId> insertVertex(
        doc::CorridorId corridorId,
        std::size_t index,
        geom::Point2 position,
        units::Length radius,
        units::Length parameter,
        chain2d::TransitionMode mode = chain2d::TransitionMode::Symmetric);

    std::optional<chain2d::VertexId> splitSegmentAt(
        geom::Point2 cursor,
        units::Length maxDistance,
        units::Length radius,
        units::Length parameter,
        chain2d::TransitionMode mode = chain2d::TransitionMode::Symmetric);

    bool removeVertex(doc::CorridorId corridorId, chain2d::VertexId vertexId);
    bool removeSelectedVertex();

    void dispatch(Action action);
    bool onPrimaryPress(
        geom::Point2 cursor,
        units::Length vertexRadius,
        units::Length curveRadius,
        units::Length insertRadius = 90.0 * mp_units::si::metre,
        units::Length insertParameter = 40.0 * mp_units::si::metre);

    bool undo();
    bool redo();

    Tool activeTool() const noexcept { return tool_; }
    std::optional<Selection> selection() const noexcept { return selection_; }
    OverlayView overlayFor(doc::CorridorId id) const;

private:
    doc::Document& document_;
    doc::SnapshotStore& store_;
    doc::History& history_;
    std::optional<Selection> selection_{};
    Tool tool_ = Tool::Select;
    bool dragging_ = false;
    bool dragCommitted_ = false;
};

} // namespace editor