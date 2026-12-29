#pragma once
#include <chain2d/chain.hpp>
#include <chain2d/vertex.hpp>
#include <cstddef>
#include <cstdint>
#include <doc/history.hpp>
#include <memory>
#include <vector>

namespace editor
{

enum class VertexField : std::uint8_t
{
    Position       = 1,
    Radius         = 2,
    Parameter      = 3,
    Locked         = 4,
    TransitionMode = 5
};

inline doc::MergeKey makeMergeKey(
    doc::CorridorId   corridorId,
    chain2d::VertexId vertexId,
    VertexField       field) noexcept
{
    doc::MergeKey key = corridorId * 11400714819323198485ULL;
    key ^= vertexId + 0x9e3779b97f4a7c15ULL + (key << 6) + (key >> 2);
    key ^= static_cast<doc::MergeKey>(field) * 0xbf58476d1ce4e5b9ULL;
    return (key == 0) ? 1 : key;
}

inline void appendFullSpan(
    const doc::Document&         doc,
    doc::CorridorId              corridorId,
    std::vector<doc::DirtySpan>& dirtyOut)
{
    const std::shared_ptr<const chain2d::Compiled> compiled = doc.compiledFor(corridorId);
    if (!compiled || compiled->elements.empty()) return;
    const curve2d::Element& last = compiled->elements.back();
    dirtyOut.push_back(doc::DirtySpan{
        corridorId,
        compiled->elements.front().start,
        last.start + last.length});
}

class UpdateVertexCommand final : public doc::Command
{
public:
    UpdateVertexCommand(
        doc::CorridorId corridorId,
        chain2d::Vertex before,
        chain2d::Vertex after,
        VertexField     field) : corridorId_(corridorId),
                             before_(before),
                             after_(after),
                             mergeKey_(makeMergeKey(corridorId, after.id, field)) {}

    void apply(doc::Document& doc, std::vector<doc::DirtySpan>& dirtyOut) override
    {
        doc.setVertex(corridorId_, after_);
        appendFullSpan(doc, corridorId_, dirtyOut);
    }

    void revert(doc::Document& doc, std::vector<doc::DirtySpan>& dirtyOut) override
    {
        doc.setVertex(corridorId_, before_);
        appendFullSpan(doc, corridorId_, dirtyOut);
    }

    doc::MergeKey mergeKey() const noexcept override { return mergeKey_; }

    bool mergeWith(const doc::Command& newer) noexcept override
    {
        const auto* rhs = dynamic_cast<const UpdateVertexCommand*>(&newer);
        if (!rhs || rhs->mergeKey_ != mergeKey_) return false;
        after_ = rhs->after_;
        return true;
    }

private:
    doc::CorridorId corridorId_ = 0;
    chain2d::Vertex before_{};
    chain2d::Vertex after_{};
    doc::MergeKey   mergeKey_ = 0;
};

class InsertVertexCommand final : public doc::Command
{
public:
    InsertVertexCommand(doc::CorridorId corridorId, std::size_t index, chain2d::Vertex vertex) : corridorId_(corridorId), index_(index), vertex_(vertex) {}

    void apply(doc::Document& doc, std::vector<doc::DirtySpan>& dirtyOut) override
    {
        doc.insertVertex(corridorId_, index_, vertex_);
        appendFullSpan(doc, corridorId_, dirtyOut);
    }

    void revert(doc::Document& doc, std::vector<doc::DirtySpan>& dirtyOut) override
    {
        doc.removeVertex(corridorId_, vertex_.id);
        appendFullSpan(doc, corridorId_, dirtyOut);
    }

private:
    doc::CorridorId corridorId_ = 0;
    std::size_t     index_      = 0;
    chain2d::Vertex vertex_{};
};

class RemoveVertexCommand final : public doc::Command
{
public:
    RemoveVertexCommand(
        doc::CorridorId corridorId,
        std::size_t     originalIndex,
        chain2d::Vertex removed) : corridorId_(corridorId),
                                   originalIndex_(originalIndex),
                                   removed_(removed) {}

    void apply(doc::Document& doc, std::vector<doc::DirtySpan>& dirtyOut) override
    {
        doc.removeVertex(corridorId_, removed_.id);
        appendFullSpan(doc, corridorId_, dirtyOut);
    }

    void revert(doc::Document& doc, std::vector<doc::DirtySpan>& dirtyOut) override
    {
        doc.insertVertex(corridorId_, originalIndex_, removed_);
        appendFullSpan(doc, corridorId_, dirtyOut);
    }

private:
    doc::CorridorId corridorId_    = 0;
    std::size_t     originalIndex_ = 0;
    chain2d::Vertex removed_{};
};

} // namespace editor
