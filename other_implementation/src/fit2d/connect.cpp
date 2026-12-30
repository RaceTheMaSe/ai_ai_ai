#include <mp-units/math.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <curve2d/element.hpp>
#include <fit2d/connect.hpp>
#include <limits>
#include <numbers>
#include <optional>
#include <vector>

namespace fit2d
{
namespace
{

using mp_units::one;
using mp_units::angular::radian;
using mp_units::si::metre;

double wrapPi(double angleRad) noexcept
{
    constexpr double kTwoPi = 2.0 * std::numbers::pi;
    double           r      = std::remainder(angleRad, kTwoPi);
    if (r <= -std::numbers::pi) r += kTwoPi;
    return r;
}

double eastM(geom::Point2 p) noexcept
{
    return (p.east.quantity_from(units::origin::east) / (1.0 * metre)).numerical_value_in(one);
}

double northM(geom::Point2 p) noexcept
{
    return (p.north.quantity_from(units::origin::north) / (1.0 * metre)).numerical_value_in(one);
}

double headingRad(units::Heading h) noexcept
{
    return (h.quantity_from(units::origin::heading) / radian).numerical_value_in(one);
}

double curvatureInvM(units::Curvature k) noexcept
{
    return (k / (radian / metre)).numerical_value_in(one);
}

// Target pose expressed inside the start boundary's local frame:
// start sits at (0, 0) with heading 0; target sits at (dx, dy) with relative heading dTheta.
struct LocalProblem
{
    double dx     = 0.0;
    double dy     = 0.0;
    double dTheta = 0.0;
    double k0     = 0.0;
    double k1     = 0.0;
};

struct Pose2D
{
    double x     = 0.0;
    double y     = 0.0;
    double theta = 0.0;
};

ElementSpec makeSpec(double lengthM, double kStart, double kEnd, double lineThreshold) noexcept
{
    const double dk = (lengthM > 1e-9) ? std::abs((kEnd - kStart) / lengthM) : 0.0;
    if (dk > 1e-9)
    {
        // Clothoid / Euler spiral (German RAL/RAA: "Klotoide / Übergangsbogen"; OpenDRIVE: <spiral>).
        return ElementSpec{
            SegmentKind::Clothoid,
            lengthM * metre,
            kStart * (radian / metre),
            kEnd * (radian / metre)};
    }
    const double kMean = 0.5 * (kStart + kEnd);
    if (std::abs(kMean) <= lineThreshold)
    {
        // Straight tangent segment (German: "Gerade"; OpenDRIVE: <line>).
        return ElementSpec{
            SegmentKind::Line,
            lengthM * metre,
            0.0 * (radian / metre),
            0.0 * (radian / metre)};
    }
    // Constant-radius circular arc (German: "Kreisbogen"; OpenDRIVE: <arc>).
    return ElementSpec{
        SegmentKind::Arc,
        lengthM * metre,
        kMean * (radian / metre),
        kMean * (radian / metre)};
}

BridgeResult finalizeResult(
    BridgeStatus             status,
    BridgeContinuity         achieved,
    std::vector<ElementSpec> specs)
{
    BridgeResult out{};
    out.status             = status;
    out.achievedContinuity = achieved;

    double totalM          = 0.0;
    double maxAbsK         = 0.0;
    for (const ElementSpec& sp : specs)
    {
        totalM += (sp.length / (1.0 * metre)).numerical_value_in(one);
        maxAbsK = std::max(maxAbsK, std::abs(curvatureInvM(sp.startCurvature)));
        maxAbsK = std::max(maxAbsK, std::abs(curvatureInvM(sp.endCurvature)));
    }

    out.specs       = std::move(specs);
    out.totalLength = totalM * metre;
    if (maxAbsK > 1e-9)
    {
        out.minRadius = (1.0 / maxAbsK) * metre;
    }
    return out;
}

// Integrates one linear-curvature segment (L, kStart -> kEnd) from `pose` using curve2d::Element
// so Fresnel/circular switching stays identical to the rest of the alignment stack.
Pose2D advanceSegment(const Pose2D& pose, double lenM, double kStart, double kEnd) noexcept
{
    if (lenM <= 1e-9) return pose;
    const double           rate = (kEnd - kStart) / lenM;
    const curve2d::Element el{
        units::Station{},
        lenM * metre,
        geom::Point2{
            units::origin::east + pose.x * metre,
            units::origin::north + pose.y * metre},
        units::origin::heading + pose.theta * radian,
        kStart * (radian / metre),
        rate * (radian / (metre * metre))};
    const curve2d::Sample end = el.evaluate(lenM * metre);
    return Pose2D{
        eastM(end.frame.origin),
        northM(end.frame.origin),
        headingRad(end.heading)};
}

// Single circular arc (or straight Line when |k| is tiny) spanning chord `chordLen`
// from unit tangent `tStart` to unit tangent `tEnd`.
std::optional<ElementSpec> buildArcFromTangents(
    double chordLen,
    double tx0,
    double ty0,
    double tx1,
    double ty1,
    double lineThreshold) noexcept
{
    if (chordLen <= 1e-7) return std::nullopt;
    const double cross = tx0 * ty1 - ty0 * tx1;
    const double dot   = std::clamp(tx0 * tx1 + ty0 * ty1, -1.0, 1.0);
    const double sweep = std::atan2(cross, dot);

    if (std::abs(sweep) <= 1e-7)
    {
        return makeSpec(chordLen, 0.0, 0.0, lineThreshold);
    }

    const double sinHalf = std::sin(0.5 * sweep);
    if (std::abs(sinHalf) <= 1e-9) return std::nullopt;
    const double radiusSigned = (0.5 * chordLen) / sinHalf;
    const double arcLen       = std::abs(radiusSigned * sweep);
    const double k            = 1.0 / radiusSigned;
    return makeSpec(arcLen, k, k, lineThreshold);
}

// Closed-form equal-distance G1 biarc connecting (0, 0, 0) to (dx, dy, dTheta).
// Equivalent domain terms:
// - CAD / CAM: symmetric biarc spline
// - Civil / Road design: compound circular curve ("Korbbogen" / "Gegenbogen" with G1 join)
std::optional<std::vector<ElementSpec>> solveG1Biarc(
    const LocalProblem& prob,
    double              lineThreshold)
{
    const double tx0 = 1.0;
    const double ty0 = 0.0;
    const double tx1 = std::cos(prob.dTheta);
    const double ty1 = std::sin(prob.dTheta);

    const double vx  = prob.dx;
    const double vy  = prob.dy;
    const double vSq = vx * vx + vy * vy;
    if (vSq <= 1e-12) return std::vector<ElementSpec>{};

    const double tSumX = tx0 + tx1;
    const double tSumY = ty0 + ty1;
    const double a     = 2.0 * (1.0 - (tx0 * tx1 + ty0 * ty1));
    const double b     = 2.0 * (vx * tSumX + vy * tSumY);

    double d           = 0.0;
    if (std::abs(a) <= 1e-10)
    {
        if (std::abs(b) <= 1e-10) return std::nullopt;
        d = vSq / b;
    }
    else
    {
        // Solve a * d^2 + b * d - v^2 = 0 for the positive tangent distance d.
        const double disc = std::max(0.0, b * b + 4.0 * a * vSq);
        d                 = (-b + std::sqrt(disc)) / (2.0 * a);
    }
    if (d <= 1e-6 || !std::isfinite(d)) return std::nullopt;

    // Equal-distance biarc join point J sits halfway between control shoulders Q0 and Q1.
    const double q0x   = d * tx0;
    const double q0y   = d * ty0;
    const double q1x   = prob.dx - d * tx1;
    const double q1y   = prob.dy - d * ty1;
    const double jx    = 0.5 * (q0x + q1x);
    const double jy    = 0.5 * (q0y + q1y);

    const double tmX   = q1x - q0x;
    const double tmY   = q1y - q0y;
    const double tmLen = std::hypot(tmX, tmY);
    if (tmLen <= 1e-9) return std::nullopt;
    const double tmx    = tmX / tmLen;
    const double tmy    = tmY / tmLen;

    const double chord1 = std::hypot(jx, jy);
    const double chord2 = std::hypot(prob.dx - jx, prob.dy - jy);
    const auto   arc1   = buildArcFromTangents(chord1, tx0, ty0, tmx, tmy, lineThreshold);
    const auto   arc2   = buildArcFromTangents(chord2, tmx, tmy, tx1, ty1, lineThreshold);
    if (!arc1 || !arc2) return std::nullopt;

    return std::vector<ElementSpec>{*arc1, *arc2};
}
// Evaluates the 3-clothoid Hermite chain parameterized by:
//   params = { L0, L1, L2, kA, kB }
// where:
//   - Segment 0 ramps curvature linearly from k0 -> kA over length L0
//   - Segment 1 ramps curvature linearly from kA -> kB over length L1
//   - Segment 2 ramps curvature linearly from kB -> k1 over length L2
// Because adjacent segments share kA and kB at their internal seams (German: "Knotenpunkte"),
// G2 curvature continuity holds identically across the entire bridge.
Pose2D evalThreeClothoids(
    const LocalProblem&          prob,
    const std::array<double, 5>& params) noexcept
{
    Pose2D p{0.0, 0.0, 0.0};
    p = advanceSegment(p, params[0], prob.k0, params[3]);
    p = advanceSegment(p, params[1], params[3], params[4]);
    p = advanceSegment(p, params[2], params[4], prob.k1);
    return p;
}

// Residual r(params) = { x(end) - dx, y(end) - dy, wrapPi(theta(end) - dTheta) }.
std::array<double, 3> residualThreeClothoids(
    const LocalProblem&          prob,
    const std::array<double, 5>& params) noexcept
{
    const Pose2D end = evalThreeClothoids(prob, params);
    return {
        end.x - prob.dx,
        end.y - prob.dy,
        wrapPi(end.theta - prob.dTheta)};
}

// Solves the 3x3 linear system A * x = b via Gaussian elimination with partial pivoting.
std::optional<std::array<double, 3>> solve3x3(
    std::array<std::array<double, 3>, 3> A,
    std::array<double, 3>                b) noexcept
{
    for (std::size_t col = 0; col != 3; ++col)
    {
        std::size_t pivot   = col;
        double      bestAbs = std::abs(A[col][col]);
        for (std::size_t row = col + 1; row != 3; ++row)
        {
            const double val = std::abs(A[row][col]);
            if (val > bestAbs)
            {
                bestAbs = val;
                pivot   = row;
            }
        }
        if (bestAbs <= 1e-13 || !std::isfinite(bestAbs))
        {
            return std::nullopt;
        }
        if (pivot != col)
        {
            std::swap(A[col], A[pivot]);
            std::swap(b[col], b[pivot]);
        }
        for (std::size_t row = col + 1; row != 3; ++row)
        {
            const double factor = A[row][col] / A[col][col];
            for (std::size_t k = col; k != 3; ++k)
            {
                A[row][k] -= factor * A[col][k];
            }
            b[row] -= factor * b[col];
        }
    }

    std::array<double, 3> x{};
    for (std::size_t idx = 3; idx != 0; --idx)
    {
        const std::size_t row = idx - 1;
        double            sum = b[row];
        for (std::size_t col = row + 1; col != 3; ++col)
        {
            sum -= A[row][col] * x[col];
        }
        x[row] = sum / A[row][row];
        if (!std::isfinite(x[row])) return std::nullopt;
    }
    return x;
}

// Damped Levenberg-Marquardt / minimum-norm Gauss-Newton solver on the 5 unknowns
// { L0, L1, L2, kA, kB } matching the 3 end-pose equations (dx, dy, dTheta) with fixed
// boundary curvatures (k0, k1). Solving normal equations (J * J^T + lambda * I) * y = -r
// with step dp = J^T * y keeps segment lengths balanced and positive.
std::optional<std::vector<ElementSpec>> solveG2ThreeClothoids(
    const LocalProblem& prob,
    std::size_t         maxIterations,
    double              lineThreshold)
{
    const double chord = std::hypot(prob.dx, prob.dy);
    if (chord <= 1e-6) return std::nullopt;

    // Seed total arc length slightly above chord length (accounting for heading turn).
    const double estTotalLen = std::max(
        chord * (1.0 + 0.08 * prob.dTheta * prob.dTheta),
        1e-2);
    const double kAvg       = 0.5 * (prob.k0 + prob.k1) + (prob.dTheta / estTotalLen) * 0.25;

    std::array<double, 5> p = {
        estTotalLen / 3.0,
        estTotalLen / 3.0,
        estTotalLen / 3.0,
        0.5 * (prob.k0 + kAvg),
        0.5 * (prob.k1 + kAvg)};

    const double minSegLen = std::max(1e-3, 0.02 * estTotalLen);
    // Column scaling balances metre-scale lengths against (1/m)-scale curvatures.
    const std::array<double, 5> colScale = {
        estTotalLen,
        estTotalLen,
        estTotalLen,
        1.0 / std::max(1.0, estTotalLen),
        1.0 / std::max(1.0, estTotalLen)};

    auto residualNorm = [](const std::array<double, 3>& r, double chordScale) noexcept {
        return std::sqrt(r[0] * r[0] + r[1] * r[1] + (chordScale * r[2]) * (chordScale * r[2]));
    };

    std::array<double, 3> r       = residualThreeClothoids(prob, p);
    double                curCost = residualNorm(r, estTotalLen);
    double                damping = 1e-3;

    for (std::size_t iter = 0; iter != maxIterations; ++iter)
    {
        if (std::hypot(r[0], r[1]) <= 1e-6 && std::abs(r[2]) <= 1e-7)
        {
            break;
        }

        // Finite-difference Jacobian J (3 x 5) in scaled parameter coordinates.
        std::array<std::array<double, 5>, 3> J{};
        for (std::size_t col = 0; col != 5; ++col)
        {
            const double          eps   = 1e-6;
            std::array<double, 5> pPlus = p;
            pPlus[col] += eps * colScale[col];
            const std::array<double, 3> rPlus = residualThreeClothoids(prob, pPlus);
            for (std::size_t row = 0; row != 3; ++row)
            {
                J[row][col] = (rPlus[row] - r[row]) / eps;
            }
        }

        // Form 3x3 damped Gram matrix G = J * J^T + damping * I.
        std::array<std::array<double, 3>, 3> G{};
        for (std::size_t i = 0; i != 3; ++i)
        {
            for (std::size_t j = 0; j != 3; ++j)
            {
                double sum = 0.0;
                for (std::size_t col = 0; col != 5; ++col)
                {
                    sum += J[i][col] * J[j][col];
                }
                G[i][j] = sum;
            }
            G[i][i] += damping;
        }

        const std::array<double, 3> negR = {-r[0], -r[1], -r[2]};
        const auto                  y    = solve3x3(G, negR);
        if (!y)
        {
            damping *= 10.0;
            continue;
        }

        std::array<double, 5> dp{};
        for (std::size_t col = 0; col != 5; ++col)
        {
            double scaledStep = 0.0;
            for (std::size_t row = 0; row != 3; ++row)
            {
                scaledStep += J[row][col] * (*y)[row];
            }
            dp[col] = scaledStep * colScale[col];
        }

        bool   accepted = false;
        double alpha    = 1.0;
        for (int ls = 0; ls != 8; ++ls)
        {
            std::array<double, 5> cand = p;
            for (std::size_t col = 0; col != 5; ++col)
            {
                cand[col] += alpha * dp[col];
            }
            for (std::size_t seg = 0; seg != 3; ++seg)
            {
                cand[seg] = std::max(minSegLen, cand[seg]);
            }
            const std::array<double, 3> rCand    = residualThreeClothoids(prob, cand);
            const double                candCost = residualNorm(rCand, estTotalLen);
            if (candCost < curCost)
            {
                p        = cand;
                r        = rCand;
                curCost  = candCost;
                damping  = std::max(1e-7, damping * 0.3);
                accepted = true;
                break;
            }
            alpha *= 0.5;
        }

        if (!accepted)
        {
            damping *= 10.0;
            if (damping > 1e8) break;
        }
    }

    if (std::hypot(r[0], r[1]) > 1e-3 || std::abs(r[2]) > 1e-4)
    {
        return std::nullopt;
    }

    return std::vector<ElementSpec>{
        makeSpec(p[0], prob.k0, p[3], lineThreshold),
        makeSpec(p[1], p[3], p[4], lineThreshold),
        makeSpec(p[2], p[4], prob.k1, lineThreshold)};
}

} // namespace

BridgeOptions defaultBridgeOptions(BridgeContinuity continuity)
{
    return BridgeOptions{
        continuity,
        /*allowG1Fallback=*/true,
        1e-3 * metre,
        1e-5 * radian,
        5e-4 * (radian / metre),
        40};
}

BridgeResult bridgeBoundaryStates(
    const BoundaryState& start,
    const BoundaryState& end,
    const BridgeOptions& options)
{
    const double x0 = eastM(start.origin);
    const double y0 = northM(start.origin);
    const double h0 = headingRad(start.heading);
    const double x1 = eastM(end.origin);
    const double y1 = northM(end.origin);
    const double h1 = headingRad(end.heading);
    const double k0 = curvatureInvM(start.curvature);
    const double k1 = curvatureInvM(end.curvature);

    if (!std::isfinite(x0) || !std::isfinite(y0) || !std::isfinite(h0) ||
        !std::isfinite(x1) || !std::isfinite(y1) || !std::isfinite(h1) ||
        !std::isfinite(k0) || !std::isfinite(k1))
    {
        return finalizeResult(BridgeStatus::DegenerateInput, BridgeContinuity::G1, {});
    }

    const double worldDx = x1 - x0;
    const double worldDy = y1 - y0;
    const double c0      = std::cos(h0);
    const double s0      = std::sin(h0);

    const LocalProblem prob{
        c0 * worldDx + s0 * worldDy,
        -s0 * worldDx + c0 * worldDy,
        wrapPi(h1 - h0),
        k0,
        k1};

    const double posTol  = (options.positionTolerance / (1.0 * metre)).numerical_value_in(one);
    const double hdgTol  = (options.headingTolerance / radian).numerical_value_in(one);
    const double lineTol = (options.lineThreshold / (radian / metre)).numerical_value_in(one);
    const double dist    = std::hypot(prob.dx, prob.dy);

    // 1. Coincident seam: chain ends already meet in position and tangent heading.
    if (dist <= posTol && std::abs(prob.dTheta) <= hdgTol)
    {
        const BridgeContinuity seamCont =
            (std::abs(prob.k1 - prob.k0) <= lineTol) ? BridgeContinuity::G2 : BridgeContinuity::G1;
        return finalizeResult(BridgeStatus::Connected, seamCont, {});
    }

    // Reject overlapping chains running backward along the same heading so we do not
    // synthesize an unintended teardrop loop.
    if (prob.dx < -posTol && std::abs(prob.dTheta) <= 0.25)
    {
        return finalizeResult(BridgeStatus::OverlappingEnds, BridgeContinuity::G1, {});
    }

    // 2. Collinear straight gap: single Line element.
    const bool zeroEndCurvatures = (std::abs(prob.k0) <= lineTol) && (std::abs(prob.k1) <= lineTol);
    if (prob.dx > posTol && std::abs(prob.dy) <= posTol && std::abs(prob.dTheta) <= hdgTol &&
        (options.continuity == BridgeContinuity::G1 || zeroEndCurvatures))
    {
        return finalizeResult(
            BridgeStatus::Connected,
            options.continuity,
            {makeSpec(prob.dx, 0.0, 0.0, lineTol)});
    }
    // 3. G2 tier: 3-clothoid Hermite bridge matching (x, y, theta, kappa) at both ends.
    if (options.continuity == BridgeContinuity::G2)
    {
        if (auto g2Specs = solveG2ThreeClothoids(prob, options.maxNewtonIterations, lineTol))
        {
            return finalizeResult(BridgeStatus::Connected, BridgeContinuity::G2, std::move(*g2Specs));
        }
        if (!options.allowG1Fallback)
        {
            return finalizeResult(BridgeStatus::NoConvergence, BridgeContinuity::G2, {});
        }
    }
    // 4. G1 tier (or explicit G1 fallback): closed-form equal-distance biarc.
    if (auto g1Specs = solveG1Biarc(prob, lineTol))
    {
        return finalizeResult(BridgeStatus::Connected, BridgeContinuity::G1, std::move(*g1Specs));
    }
    return finalizeResult(BridgeStatus::NoConvergence, BridgeContinuity::G1, {});
}
} // namespace fit2d