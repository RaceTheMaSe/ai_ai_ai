#include <curve2d/element.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>
#include <mp-units/math.h>

namespace curve2d {
namespace {

using mp_units::one;
using mp_units::angular::radian;
using mp_units::si::metre;

void evalMoments(double b, std::array<double, 7>& X, std::array<double, 7>& Y) {
    if (std::abs(b) <= 1e-2) {
        for (int k = 0; k <= 6; ++k) {
            const double b2 = b * b;
            const double b4 = b2 * b2;
            X[k] = 1.0 / (k + 1)
                 - 0.5 * b2 / (k + 3)
                 + (b4 / 24.0) / (k + 5)
                 - (b4 * b2 / 720.0) / (k + 7);
            Y[k] = b / (k + 2)
                 - (b * b2 / 6.0) / (k + 4)
                 + (b * b4 / 120.0) / (k + 6);
        }
        return;
    }

    const double cb = std::cos(b);
    const double sb = std::sin(b);
    X[0] = sb / b;
    Y[0] = (1.0 - cb) / b;
    for (int k = 1; k <= 6; ++k) {
        X[k] = (sb - static_cast<double>(k) * Y[k - 1]) / b;
        Y[k] = (-cb + static_cast<double>(k) * X[k - 1]) / b;
    }
}

std::pair<double, double> evalNormalizedFresnel(double a, double b) {
    if (std::abs(a) <= 1e-2) {
        std::array<double, 7> X{};
        std::array<double, 7> Y{};
        evalMoments(b, X, Y);

        const double h = 0.5 * a;
        const double h2 = 0.5 * h * h;
        const double h3 = (h * h * h) / 6.0;

        const double c = (X[0] - h2 * X[4]) - (h * Y[2] - h3 * Y[6]);
        const double s = (Y[0] - h2 * Y[4]) + (h * X[2] - h3 * X[6]);
        return {c, s};
    }

    static constexpr std::array<double, 8> kNodes = {
        -0.96028985649753623, -0.79666647741362674,
        -0.52553240991632899, -0.18343464249564980,
         0.18343464249564980,  0.52553240991632899,
         0.79666647741362674,  0.96028985649753623
    };
    static constexpr std::array<double, 8> kWeights = {
        0.10122853629037626, 0.22238103445337447,
        0.31370664587788729, 0.36268378337836198,
        0.36268378337836198, 0.31370664587788729,
        0.22238103445337447, 0.10122853629037626
    };

    const double phaseBound = 0.5 * std::abs(a) + std::abs(b);
    const int panels = std::max(1, static_cast<int>(std::ceil(phaseBound)));
    const double dt = 1.0 / static_cast<double>(panels);
    const double halfDt = 0.5 * dt;

    double sumC = 0.0;
    double sumS = 0.0;
    for (int p = 0; p < panels; ++p) {
        const double mid = (static_cast<double>(p) + 0.5) * dt;
        for (std::size_t i = 0; i < kNodes.size(); ++i) {
            const double t = mid + halfDt * kNodes[i];
            const double phase = (0.5 * a * t + b) * t;
            sumC += kWeights[i] * std::cos(phase);
            sumS += kWeights[i] * std::sin(phase);
        }
    }
    return {halfDt * sumC, halfDt * sumS};
}

} // namespace

units::Length Bounds::lowerBoundDistance(geom::Point2 query) const noexcept {
    const units::East clampedE = std::clamp(query.east, min.east, max.east);
    const units::North clampedN = std::clamp(query.north, min.north, max.north);
    const geom::Vector2<units::Length> delta = query - geom::Point2{clampedE, clampedN};
    return mp_units::hypot(delta.x, delta.y);
}

Sample Element::evaluate(units::Length local) const {
    const units::Length u = std::clamp(local, 0.0 * metre, length);
    const units::Angle deltaHeading = startCurvature * u + 0.5 * curvatureRate * u * u;
    const units::Heading heading = startHeading + deltaHeading;
    const units::Curvature kappa = startCurvature + curvatureRate * u;

    const double a = ((curvatureRate * u * u) / radian).numerical_value_in(one);
    const double b = ((startCurvature * u) / radian).numerical_value_in(one);
    const auto [localC, localS] = evalNormalizedFresnel(a, b);

    const geom::Direction2 startTangent = geom::Direction2::fromHeading(startHeading);
    const geom::Direction2 startLeft = startTangent.rotatedLeftQuarterTurn();
    const geom::Point2 pos =
        origin + (localC * u) * startTangent + (localS * u) * startLeft;

    const geom::Direction2 tangent = geom::Direction2::fromHeading(heading);
    const geom::Direction2 left = tangent.rotatedLeftQuarterTurn();

    return Sample{
        start + u,
        geom::Frame2{pos, tangent, left},
        heading,
        kappa,
        curvatureRate
    };
}

Bounds Element::bounds(units::Length margin) const {
    const units::Angle totalSweep =
        mp_units::abs(startCurvature * length) +
        0.5 * mp_units::abs(curvatureRate * length * length);
    const int steps = std::max(
        4, static_cast<int>(std::ceil((totalSweep / (0.25 * radian)).numerical_value_in(one))));

    units::East minE = origin.east;
    units::East maxE = origin.east;
    units::North minN = origin.north;
    units::North maxN = origin.north;

    for (int i = 1; i <= steps; ++i) {
        const double frac = static_cast<double>(i) / static_cast<double>(steps);
        const geom::Point2 p = evaluate(frac * length).frame.origin;
        minE = std::min(minE, p.east);
        maxE = std::max(maxE, p.east);
        minN = std::min(minN, p.north);
        maxN = std::max(maxN, p.north);
    }

    return Bounds{
        geom::Point2{minE - margin, minN - margin},
        geom::Point2{maxE + margin, maxN + margin}
    };
}

} // namespace curve2d
