#include <mp-units/math.h>

#include <algorithm>
#include <chain2d/chain.hpp>
#include <cmath>
#include <numbers>
#include <vector>

namespace chain2d
{
namespace
{

using mp_units::one;
using mp_units::angular::radian;
using mp_units::si::metre;

struct BendSolution
{
    units::Length        A{};
    units::Length        effR{};
    units::Length        spiralLen{};
    units::Length        arcLen{};
    units::Length        tangentDist{};
    units::CurvatureRate dk{};
    double               tau = 0.0;
};

struct Corner
{
    bool             active = false;
    double           sign   = 1.0;
    double           delta  = 0.0;
    units::Heading   hIn{};
    units::Heading   hOut{};
    geom::Direction2 dIn = geom::Direction2::fromHeading(units::Heading{});
    units::Length    legIn{};
    units::Length    legOut{};
    units::Length    desiredT{};
};

double wrapPi(double angleRad) noexcept
{
    constexpr double kTwoPi = 2.0 * std::numbers::pi;
    double           r      = std::remainder(angleRad, kTwoPi);
    if (r <= -std::numbers::pi) r += kTwoPi;
    return r;
}

geom::Direction2 directionBetween(geom::Point2 a, geom::Point2 b, units::Length& outLen)
{
    const geom::Vector2<units::Length> d = b - a;
    outLen                               = mp_units::hypot(d.x, d.y);
    const auto dir                       = geom::Direction2::tryNormalize(d, 1e-9 * metre);
    return dir ? *dir : geom::Direction2::fromHeading(units::Heading{});
}

units::Heading headingOf(geom::Direction2 d) noexcept
{
    return units::origin::heading + std::atan2(d.y(), d.x()) * radian;
}

BendSolution evaluateBend(
    double        delta,
    double        sign,
    units::Length candA,
    units::Length baseR,
    bool          allowApexCollapse)
{
    const bool          hasClothoid = (candA > 1e-6 * metre);
    const units::Length apexR       = hasClothoid ? (candA / std::sqrt(delta)) : baseR;
    const bool          isApexPair  = allowApexCollapse && hasClothoid && (apexR >= baseR);

    const units::Length effR        = isApexPair ? apexR : baseR;
    const units::Length spiralLen   = hasClothoid ? (isApexPair ? (candA * std::sqrt(delta)) : ((candA * candA) / effR)) : (0.0 * metre);
    const double        tau         = isApexPair ? (0.5 * delta) : ((spiralLen / (2.0 * effR)) * one).numerical_value_in(one);

    const units::CurvatureRate dk   = hasClothoid ? (sign * radian) / (candA * candA) : 0.0 * (radian / (metre * metre));

    geom::Vector2<units::Length> endLocal{};
    if (spiralLen > 1e-6 * metre)
    {
        const curve2d::Element probe{
            units::Station{}, spiralLen, geom::Point2{}, units::Heading{},
            0.0 * (radian / metre), dk};
        endLocal = probe.evaluate(spiralLen).frame.origin - geom::Point2{};
    }

    const units::Length dr    = sign * endLocal.y - effR * (1.0 - std::cos(tau));
    const units::Length xm    = endLocal.x - effR * std::sin(tau);
    const units::Length tDist = xm + (effR + dr) * std::tan(0.5 * delta);
    const units::Length arcLen =
        isApexPair ? 0.0 * metre : std::max(0.0 * metre, effR * (delta - 2.0 * tau));

    return BendSolution{candA, effR, spiralLen, arcLen, tDist, dk, tau};
}

units::Length shareLeg(units::Length legLen, units::Length mine, units::Length neighbor)
{
    const units::Length total = mine + neighbor;
    if (total <= legLen || total <= 1e-9 * metre) return legLen;
    const double ratio = (mine / total).numerical_value_in(one);
    return ratio * legLen;
}

BendSolution fitBendToBudget(
    const Corner& c,
    units::Length reqA,
    units::Length reqR,
    units::Length budget)
{
    units::Length      baseR = reqR;
    const BendSolution zeroA = evaluateBend(c.delta, c.sign, 0.0 * metre, baseR, true);
    if (zeroA.tangentDist > budget && budget > 1e-4 * metre)
    {
        baseR = std::max(1e-3 * metre, budget / std::tan(0.5 * c.delta));
    }

    const BendSolution full = evaluateBend(c.delta, c.sign, reqA, baseR, true);
    if (full.tangentDist <= budget) return full;

    units::Length lo = 0.0 * metre;
    units::Length hi = reqA;
    for (int iter = 0; iter != 36; ++iter)
    {
        const units::Length mid = 0.5 * (lo + hi);
        if (evaluateBend(c.delta, c.sign, mid, baseR, true).tangentDist <= budget)
        {
            lo = mid;
        }
        else
        {
            hi = mid;
        }
    }
    return evaluateBend(c.delta, c.sign, lo, baseR, true);
}

std::vector<Corner> analyzeCorners(std::span<const Vertex> vertices)
{
    const std::size_t   count = vertices.size();
    std::vector<Corner> corners(count);
    if (count == 0 || count == 1 || count == 2) return corners;

    for (std::size_t i = 1; i + 1 != count; ++i)
    {
        const Vertex& pi            = vertices[i];
        Corner&       c             = corners[i];
        c.dIn                       = directionBetween(vertices[i - 1].position, pi.position, c.legIn);
        const geom::Direction2 dOut = directionBetween(pi.position, vertices[i + 1].position, c.legOut);
        c.hIn                       = headingOf(c.dIn);
        c.hOut                      = headingOf(dOut);

        const double deltaSigned    = wrapPi(((c.hOut - c.hIn) / radian).numerical_value_in(one));
        c.delta                     = std::abs(deltaSigned);
        if (c.delta <= 1e-5 || pi.radius <= 1e-4 * metre) continue;

        c.active                 = true;
        c.sign                   = (deltaSigned >= 0.0) ? 1.0 : -1.0;
        const units::Length reqA = std::max(0.0 * metre, pi.parameter);
        c.desiredT               = evaluateBend(c.delta, c.sign, reqA, pi.radius, true).tangentDist;
    }
    return corners;
}

} // namespace

Compiled compile(std::span<const Vertex> vertices, units::Length margin, CompileMode mode)
{
    Compiled result{};
    if (vertices.size() == 0 || vertices.size() == 1)
    {
        result.issues.push_back(Issue{0, IssueCode::TooFewVertices});
        return result;
    }

    const std::size_t         count   = vertices.size();
    const std::vector<Corner> corners = analyzeCorners(vertices);
    geom::Point2              cursor  = vertices.front().position;
    units::Station            station{};

    auto append = [&](
                      units::Length        len,
                      units::Heading       h0,
                      units::Curvature     k0,
                      units::CurvatureRate dk,
                      VertexId             owner) {
        if (len <= 1e-3 * metre) return;
        const curve2d::Element el{station, len, cursor, h0, k0, dk};
        const curve2d::Sample  end = el.evaluate(len);
        result.elements.push_back(el);
        result.bounds.push_back(el.bounds(margin));
        result.origins.push_back(owner);
        cursor  = end.frame.origin;
        station = end.station;
    };

    for (std::size_t i = 1; i + 1 != count; ++i)
    {
        const Vertex& pi = vertices[i];
        const Corner& c  = corners[i];
        if (!c.active)
        {
            if (pi.radius <= 1e-4 * metre && c.delta > 1e-5)
            {
                result.issues.push_back(Issue{i, IssueCode::ZeroRadius});
                return result;
            }
            continue;
        }

        const units::Length reqA       = std::max(0.0 * metre, pi.parameter);
        const bool          useAutoFit = (mode == CompileMode::AutoFit) && !pi.locked;
        BendSolution        bend{};

        if (useAutoFit)
        {
            const units::Length prevT  = (i > 1) ? corners[i - 1].desiredT : (0.0 * metre);
            const units::Length nextT  = (i + 2 != count) ? corners[i + 1].desiredT : (0.0 * metre);
            const units::Length inCap  = shareLeg(c.legIn, c.desiredT, prevT);
            const units::Length outCap = shareLeg(c.legOut, c.desiredT, nextT);
            const units::Length budget = std::max(0.0 * metre, std::min(inCap, outCap));
            bend                       = fitBendToBudget(c, reqA, pi.radius, budget);
        }
        else
        {
            bend = evaluateBend(c.delta, c.sign, reqA, pi.radius, false);
            if (2.0 * bend.tau > c.delta + 1e-6)
            {
                result.issues.push_back(Issue{i, IssueCode::TransitionOverlap});
                return result;
            }
        }

        const geom::Point2                 tsPoint     = pi.position + (-bend.tangentDist) * c.dIn;
        const geom::Vector2<units::Length> toTs        = tsPoint - cursor;
        const units::Length                rawStraight = toTs.x * c.dIn.x() + toTs.y * c.dIn.y();
        const bool                         overshootsLast =
            (i + 2 == count) && (bend.tangentDist > c.legOut + 1e-3 * metre);

        if (!useAutoFit && (rawStraight <= -1e-3 * metre || overshootsLast))
        {
            result.issues.push_back(Issue{i, IssueCode::TangentOverlap});
            return result;
        }

        const units::Length straightLen = std::max(0.0 * metre, rawStraight);
        append(straightLen, c.hIn, 0.0 * (radian / metre), 0.0 * (radian / (metre * metre)), 0);
        append(bend.spiralLen, c.hIn, 0.0 * (radian / metre), bend.dk, pi.id);
        append(
            bend.arcLen,
            c.hIn + (c.sign * bend.tau) * radian,
            (c.sign * radian) / bend.effR,
            0.0 * (radian / (metre * metre)),
            pi.id);
        append(
            bend.spiralLen,
            c.hOut - (c.sign * bend.tau) * radian,
            (c.sign * radian) / bend.effR,
            -bend.dk,
            pi.id);
    }

    units::Length          tailLen{};
    const geom::Direction2 dTail = directionBetween(cursor, vertices.back().position, tailLen);
    append(tailLen, headingOf(dTail), 0.0 * (radian / metre), 0.0 * (radian / (metre * metre)), 0);
    return result;
}

std::vector<Vertex> solveAutoFit(std::span<const Vertex> vertices)
{
    std::vector<Vertex> out(vertices.begin(), vertices.end());
    if (out.size() == 0 || out.size() == 1 || out.size() == 2) return out;

    const std::vector<Corner> corners = analyzeCorners(out);
    for (std::size_t i = 1; i + 1 != out.size(); ++i)
    {
        if (!corners[i].active || out[i].locked) continue;
        const units::Length prevT  = (i > 1) ? corners[i - 1].desiredT : (0.0 * metre);
        const units::Length nextT  = (i + 2 != out.size()) ? corners[i + 1].desiredT : (0.0 * metre);
        const units::Length inCap  = shareLeg(corners[i].legIn, corners[i].desiredT, prevT);
        const units::Length outCap = shareLeg(corners[i].legOut, corners[i].desiredT, nextT);
        const units::Length budget = std::max(0.0 * metre, std::min(inCap, outCap));

        const BendSolution solved  = fitBendToBudget(
            corners[i], std::max(0.0 * metre, out[i].parameter), out[i].radius, budget);
        out[i].radius    = solved.effR;
        out[i].parameter = solved.A;
    }
    return out;
}
std::optional<units::Length> apexParameterFor(
    std::span<const Vertex> vertices,
    std::size_t             vertexIndex)
{
    const std::vector corners = analyzeCorners(vertices);
    if (vertexIndex == 0 || vertexIndex + 1 >= vertices.size() || !corners[vertexIndex].active)
    {
        return std::nullopt;
    }
    return vertices[vertexIndex].radius * std::sqrt(corners[vertexIndex].delta);
}
std::optional<units::Length> maxFittingParameterFor(
    std::span<const Vertex> vertices,
    std::size_t             vertexIndex,
    units::Length           maxTangent)
{
    const auto apex = apexParameterFor(vertices, vertexIndex);
    if (!apex) return std::nullopt;
    const std::vector   corners = analyzeCorners(vertices);
    const Corner&       c       = corners[vertexIndex];
    const units::Length R       = vertices[vertexIndex].radius;
    if (evaluateBend(c.delta, c.sign, 0.0 * metre, R, false).tangentDist > maxTangent)
    {
        return std::nullopt;
    }
    if (evaluateBend(c.delta, c.sign, *apex, R, false).tangentDist <= maxTangent)
    {
        return *apex;
    }
    units::Length lo = 0.0 * metre;
    units::Length hi = *apex;
    for (int iter = 0; iter != 36; ++iter)
    {
        const units::Length mid = 0.5 * (lo + hi);
        if (evaluateBend(c.delta, c.sign, mid, R, false).tangentDist <= maxTangent)
        {
            lo = mid;
        }
        else
        {
            hi = mid;
        }
    }
    return lo;
}
} // namespace chain2d
