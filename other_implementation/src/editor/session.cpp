#include <algorithm>
#include <editor/commands.hpp>
#include <editor/pick.hpp>
#include <editor/session.hpp>
#include <memory>

namespace editor
{
namespace
{

using mp_units::si::metre;

template <typename Mutate>
bool editVertex(
    doc::Document&                  doc,
    doc::SnapshotStore&             store,
    doc::History&                   history,
    const std::optional<Selection>& selection,
    VertexField                     field,
    bool                            gestureOpen,
    Mutate&&                        mutate)
{
    if (!selection || !selection->vertexId) return false;
    const std::optional<chain2d::Vertex> before =
        doc.findVertex(selection->corridorId, *selection->vertexId);
    if (!before) return false;

    chain2d::Vertex after = *before;
    mutate(after);
    history.execute(
        std::make_unique<UpdateVertexCommand>(selection->corridorId, *before, after, field),
        doc,
        store,
        gestureOpen);
    return true;
}

} // namespace

Session::Session(doc::Document& document, doc::SnapshotStore& store, doc::History& history) : document_(document), store_(store), history_(history) {}

std::optional<Selection> Session::pick(
    geom::Point2  cursor,
    units::Length vertexRadius,
    units::Length curveRadius)
{
    const std::shared_ptr<const doc::Snapshot> snap = store_.load();
    if (const std::optional<HandleHit> handle = pickHandle(*snap, cursor, vertexRadius))
    {
        selection_ = Selection{handle->corridorId, handle->vertexId};
        return selection_;
    }
    if (const std::optional<CurveHit> curve = pickCurve(*snap, cursor, curveRadius))
    {
        selection_ = Selection{curve->state->id, curve->owner};
        return selection_;
    }
    selection_.reset();
    return selection_;
}

bool Session::beginVertexDrag(geom::Point2 cursor, units::Length vertexRadius)
{
    const std::optional<Selection> hit = pick(cursor, vertexRadius, 0.0 * metre);
    dragging_                          = (hit && hit->vertexId.has_value());
    dragCommitted_                     = false;
    return dragging_;
}

void Session::updateVertexDrag(geom::Point2 cursor)
{
    if (!dragging_) return;
    const bool updated = editVertex(
        document_, store_, history_, selection_,
        VertexField::Position, /*gestureOpen=*/dragCommitted_,
        [cursor](chain2d::Vertex& v) { v.position = cursor; });
    if (updated)
    {
        dragCommitted_ = true;
    }
}

void Session::endVertexDrag() noexcept
{
    dragging_      = false;
    dragCommitted_ = false;
}

bool Session::setSelectedRadius(units::Length radius)
{
    if (radius <= 0.0 * metre) return false;
    return editVertex(document_, store_, history_, selection_, VertexField::Radius, false,
                      [radius](chain2d::Vertex& v) { v.radius = radius; });
}

bool Session::setSelectedParameter(units::Length parameter)
{
    if (parameter < 0.0 * metre) return false;
    return editVertex(document_, store_, history_, selection_, VertexField::Parameter, false,
                      [parameter](chain2d::Vertex& v) { v.parameter = parameter; });
}

bool Session::setSelectedLocked(bool locked)
{
    return editVertex(document_, store_, history_, selection_, VertexField::Locked, false,
                      [locked](chain2d::Vertex& v) { v.locked = locked; });
}

bool Session::setSelectedTransitionMode(chain2d::TransitionMode mode) {
    return editVertex(
        document_, store_, history_, selection_,
        VertexField::TransitionMode, false,
        [mode](chain2d::Vertex& v) { v.mode = mode; });
}

std::optional<chain2d::VertexId> Session::insertVertex(
    doc::CorridorId         corridorId,
    std::size_t             index,
    geom::Point2            position,
    units::Length           radius,
    units::Length           parameter,
    chain2d::TransitionMode mode)
{
    if (radius <= 0.0 * metre || parameter < 0.0 * metre) return std::nullopt;

    const std::size_t       clamped = std::min(index, document_.verticesFor(corridorId).size());
    const chain2d::VertexId id      = document_.nextVertexId();
    const chain2d::Vertex   created{position, radius, parameter, mode, false, id};

    endVertexDrag();
    history_.execute(
        std::make_unique<InsertVertexCommand>(corridorId, clamped, created),
        document_, store_, false);
    selection_ = Selection{corridorId, id};
    return id;
}

std::optional<chain2d::VertexId> Session::splitSegmentAt(
    geom::Point2            cursor,
    units::Length           maxDistance,
    units::Length           radius,
    units::Length           parameter,
    chain2d::TransitionMode mode)
{
    const std::shared_ptr<const doc::Snapshot> snap  = store_.load();
    const std::optional<CurveHit>              curve = pickCurve(*snap, cursor, maxDistance);
    if (!curve || !curve->state->vertices || curve->state->vertices->size() < 2)
    {
        return std::nullopt;
    }

    const std::size_t slot = findInsertSlot(*curve->state->vertices, *curve);
    return insertVertex(
        curve->state->id, slot, curve->hit.sample.frame.origin, radius, parameter, mode);
}

bool Session::removeVertex(doc::CorridorId corridorId, chain2d::VertexId vertexId)
{
    const auto existing = document_.verticesFor(corridorId);
    if (existing.size() <= 2) return false;

    const auto it = std::find_if(existing.begin(), existing.end(),
                                 [vertexId](const chain2d::Vertex& v) { return v.id == vertexId; });
    if (it == existing.end()) return false;

    const auto index = static_cast<std::size_t>(it - existing.begin());
    endVertexDrag();
    history_.execute(
        std::make_unique<RemoveVertexCommand>(corridorId, index, *it),
        document_, store_, false);

    if (selection_ && selection_->corridorId == corridorId && selection_->vertexId == vertexId)
    {
        selection_->vertexId.reset();
    }
    return true;
}

bool Session::removeSelectedVertex()
{
    if (!selection_ || !selection_->vertexId) return false;
    return removeVertex(selection_->corridorId, *selection_->vertexId);
}

bool Session::onPrimaryPress(
    geom::Point2  cursor,
    units::Length vertexRadius,
    units::Length curveRadius,
    units::Length insertRadius,
    units::Length insertParameter)
{
    switch (tool_)
    {
        case Tool::Select:
            if (beginVertexDrag(cursor, vertexRadius)) return true;
            return pick(cursor, vertexRadius, curveRadius).has_value();

        case Tool::Insert:
        {
            if (splitSegmentAt(cursor, curveRadius, insertRadius, insertParameter))
            {
                return true;
            }
            const doc::CorridorId targetId =
                selection_ ? selection_->corridorId : doc::CorridorId{1};
            const std::size_t endIndex = document_.verticesFor(targetId).size();
            return insertVertex(
                       targetId, endIndex, cursor, insertRadius, insertParameter)
                .has_value();
        }

        case Tool::Delete:
        {
            const std::shared_ptr<const doc::Snapshot> snap   = store_.load();
            const std::optional<HandleHit>             handle = pickHandle(*snap, cursor, vertexRadius);
            return handle ? removeVertex(handle->corridorId, handle->vertexId) : false;
        }
    }
    return false;
}

void Session::dispatch(Action action)
{
    switch (action)
    {
        case Action::Undo:
            undo();
            break;
        case Action::Redo:
            redo();
            break;
        case Action::DeleteSelected:
            removeSelectedVertex();
            break;
        case Action::ToggleLockSelected:
            if (selection_ && selection_->vertexId)
            {
                if (const auto v = document_.findVertex(selection_->corridorId, *selection_->vertexId))
                {
                    setSelectedLocked(!v->locked);
                }
            }
            break;
        case Action::Cancel:
            if (dragging_)
            {
                if (dragCommitted_)
                {
                    history_.discardLast(document_, store_);
                }
                endVertexDrag();
            }
            else
            {
                tool_ = Tool::Select;
            }
            break;
        case Action::ToolSelect:
            endVertexDrag();
            tool_ = Tool::Select;
            break;
        case Action::ToolInsert:
            endVertexDrag();
            tool_ = Tool::Insert;
            break;
        case Action::ToolDelete:
            endVertexDrag();
            tool_ = Tool::Delete;
            break;
    }
}
bool Session::undo()
{
    endVertexDrag();
    return history_.undo(document_, store_);
}
bool Session::redo()
{
    endVertexDrag();
    return history_.redo(document_, store_);
}
OverlayView Session::overlayFor(doc::CorridorId id) const
{
    OverlayView           view{};
    const std::shared_ptr state = store_.load()->find(id);
    if (!state) return view;
    if (state->vertices)
    {
        for (const chain2d::Vertex& v : *state->vertices)
        {
            view.vertexIds.push_back(v.id);
            view.controlPolygon.push_back(v.position);
            view.lockedFlags.push_back(v.locked);
        }
    }
    view.issues = state->issues;
    return view;
}
} // namespace editor
