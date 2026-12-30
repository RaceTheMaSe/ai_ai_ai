#include <doc/source.hpp>

#include <mp-units/math.h>

namespace doc {
namespace {

using mp_units::angular::radian;
using mp_units::si::metre;

constexpr units::Curvature kCurvatureMatchTol = 1e-6 * (radian / metre);

} // namespace

chain2d::Compiled compileElementChain(
    const ElementChain& chain,
    units::Length boundsMargin,
    std::vector<SeamContinuity>* outSeams)
{
    chain2d::Compiled result{};
    if (outSeams != nullptr) {
        outSeams->clear();
    }

    if (chain.specs.empty()) {
        result.issues.push_back(chain2d::Issue{0, chain2d::IssueCode::TooFewVertices});
        return result;
    }

    std::vector<fit2d::ElementSpec> validSpecs;
    validSpecs.reserve(chain.specs.size());
    for (const fit2d::ElementSpec& sp : chain.specs) {
        if (sp.length > 1e-4 * metre) {
            validSpecs.push_back(sp);
        }
    }

    if (validSpecs.empty()) {
        result.issues.push_back(chain2d::Issue{0, chain2d::IssueCode::TooFewVertices});
        return result;
    }

    result.elements = fit2d::materializeElements(
        chain.startOrigin,
        chain.startHeading,
        validSpecs,
        boundsMargin);

    result.bounds.reserve(result.elements.size());
    result.origins.reserve(result.elements.size());
    for (std::size_t idx = 0; idx != result.elements.size(); ++idx) {
        result.bounds.push_back(result.elements[idx].bounds(boundsMargin));
        result.origins.push_back(static_cast<chain2d::VertexId>(idx + 1));
    }

    if (outSeams != nullptr && validSpecs.size() >= 2) {
        outSeams->reserve(validSpecs.size() - 1);
        for (std::size_t idx = 0; idx + 1 != validSpecs.size(); ++idx) {
            const units::Curvature jump =
                mp_units::abs(validSpecs[idx + 1].startCurvature - validSpecs[idx].endCurvature);
            outSeams->push_back(
                (jump <= kCurvatureMatchTol) ? SeamContinuity::G2 : SeamContinuity::G1);
        }
    }

    return result;
}

chain2d::Compiled compileSource(
    const CorridorSource& source,
    units::Length boundsMargin,
    chain2d::CompileMode piMode,
    std::vector<SeamContinuity>* outSeams)
{
    if (const auto* pi = std::get_if<PiChain>(&source)) {
        if (outSeams != nullptr) {
            outSeams->clear();
        }
        return chain2d::compile(pi->vertices, boundsMargin, piMode);
    }
    return compileElementChain(std::get<ElementChain>(source), boundsMargin, outSeams);
}

} // namespace doc
