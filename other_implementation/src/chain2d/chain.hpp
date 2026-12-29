#pragma once
#include <chain2d/vertex.hpp>
#include <cstddef>
#include <cstdint>
#include <curve2d/element.hpp>
#include <curve2d/project.hpp>
#include <limits>
#include <optional>
#include <span>
#include <units/quantity.hpp>
#include <vector>

namespace chain2d
{

enum class IssueCode : std::uint8_t
{
    TooFewVertices,
    TransitionOverlap,
    TangentOverlap,
    ZeroRadius
};

enum class CompileMode : std::uint8_t
{
    Strict, // uses stored radius and parameter verbatim; reports overlap issues
    AutoFit // shares legs proportionally and fits A / R (plus C -> C apex) non-destructively
};

struct Issue
{
    std::size_t vertexIndex = 0;
    IssueCode   code        = IssueCode::TooFewVertices;
};

struct Compiled
{
    std::vector<curve2d::Element> elements;
    std::vector<curve2d::Bounds>  bounds;
    std::vector<VertexId>         origins;
    std::vector<Issue>            issues;

    bool valid() const noexcept { return issues.empty(); }
};

Compiled compile(
    std::span<const Vertex> vertices,
    units::Length           margin,
    CompileMode             mode = CompileMode::Strict);

// Computes the effective (R, A) values that AutoFit uses without altering `vertices`.
std::vector<Vertex> solveAutoFit(std::span<const Vertex> vertices);

std::optional<units::Length> apexParameterFor(
    std::span<const Vertex> vertices,
    std::size_t             vertexIndex);

std::optional<units::Length> maxFittingParameterFor(
    std::span<const Vertex> vertices,
    std::size_t             vertexIndex,
    units::Length           maxTangent);

} // namespace chain2d
