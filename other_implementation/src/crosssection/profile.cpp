#include <crosssection/profile.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>

#include <mp-units/math.h>

namespace crosssection {
namespace {

using mp_units::one;
using mp_units::angular::radian;
using mp_units::si::metre;

constexpr units::CrossSlope kDefaultCrownSlope = -0.025 * one;
constexpr units::Length kStationMergeTol = 1e-3 * metre;

void evaluateSide(
    const std::vector<LaneBand>& bands,
    const curve2d::Sample& smp,
    units::Elevation refZ,
    double outwardSign,
    units::CrossSlope outwardSlope,
    SideStripSample& out)
{
    out.edges.clear();
    out.edges.reserve(bands.size() + 1);

    units::Length cumOffset = 0.0 * metre;
    out.edges.push_back(geom::Point3{
        smp.frame.origin.east,
        smp.frame.origin.north,
        refZ
    });

    for (const LaneBand& band : bands) {
        cumOffset = cumOffset + band.width;
        const geom::Point2 xy =
            smp.frame.origin + (outwardSign * cumOffset) * smp.frame.left;
        const units::Elevation z = refZ + cumOffset * outwardSlope;
        out.edges.push_back(geom::Point3{xy.east, xy.north, z});
    }
}

} // namespace
CrossSectionSpec makeTemplate(CrossSectionTemplate kind) {
    CrossSectionSpec spec{};
    spec.slopeKeys.push_back(CrossSlopeKey{
        units::origin::station + 0.0 * metre,
        kDefaultCrownSlope,
        kDefaultCrownSlope
    });

    if (kind == CrossSectionTemplate::UrbanTwoLane) {
        const std::vector<LaneBand> side{
            LaneBand{LaneKind::Driving,  3.25 * metre},
            LaneBand{LaneKind::Curb,     0.15 * metre},
            LaneBand{LaneKind::Sidewalk, 2.00 * metre}
        };
        spec.leftBands = side;
        spec.rightBands = side;
        return spec;
    }

    if (kind == CrossSectionTemplate::DividedFourLane) {
        const std::vector<LaneBand> side{
            LaneBand{LaneKind::Median,   0.50 * metre},
            LaneBand{LaneKind::Driving,  3.50 * metre},
            LaneBand{LaneKind::Driving,  3.50 * metre},
            LaneBand{LaneKind::Shoulder, 2.00 * metre}
        };
        spec.leftBands = side;
        spec.rightBands = side;
        return spec;
    }

    const std::vector<LaneBand> ruralSide{
        LaneBand{LaneKind::Driving,  3.50 * metre},
        LaneBand{LaneKind::Shoulder, 1.50 * metre}
    };
    spec.leftBands = ruralSide;
    spec.rightBands = ruralSide;
    return spec;
}

BankingParams defaultBankingParams() noexcept {
    return BankingParams{
        kDefaultCrownSlope,
        0.070 * one,
        0.005 * (radian / metre),
        0.0005 * (radian / metre)
    };
}
CrossSlopeSample slopeForCurvature(
    units::Curvature kappa,
    const BankingParams& params) noexcept
{
    const double kVal = (kappa / (radian / metre)).numerical_value_in(one);
    const double kAbs = std::abs(kVal);
    const double kStraight =
        (params.straightKappa / (radian / metre)).numerical_value_in(one);
    if (kAbs <= kStraight) {
        return CrossSlopeSample{params.crownSlope, params.crownSlope};
    }

    const double kFull = std::max(
        kStraight + 1e-6,
        (params.fullBankKappa / (radian / metre)).numerical_value_in(one));
    const double t = std::clamp((kAbs - kStraight) / (kFull - kStraight), 0.0, 1.0);
    const double crownMag = std::abs(params.crownSlope.numerical_value_in(one));
    const double maxMag = std::max(
        crownMag, std::abs(params.maxBankSlope.numerical_value_in(one)));
    const double bankMag = crownMag + t * (maxMag - crownMag);

    // Left turn (k > 0): inner left edge falls (-bankMag), outer right rises (+bankMag).
    // Right turn (k < 0): inner right edge falls (-bankMag), outer left rises (+bankMag).
    if (kVal > 0.0) {
        return CrossSlopeSample{-bankMag * one, +bankMag * one};
    }
    return CrossSlopeSample{+bankMag * one, -bankMag * one};
}

std::vector<CrossSlopeKey> generateSuperelevationKeys(
    std::span<const curve2d::Element> elements,
    const BankingParams& params)
{
    CrossSectionSpec temp{};
    for (const curve2d::Element& el : elements) {
        const curve2d::Sample s0 = el.evaluate(0.0 * metre);
        const curve2d::Sample s1 = el.evaluate(el.length);
        const CrossSlopeSample q0 = slopeForCurvature(s0.curvature, params);
        const CrossSlopeSample q1 = slopeForCurvature(s1.curvature, params);
        upsertCrossSlopeKey(temp, CrossSlopeKey{s0.station, q0.left, q0.right});
        upsertCrossSlopeKey(temp, CrossSlopeKey{s1.station, q1.left, q1.right});
    }
    return temp.slopeKeys;
}
void upsertCrossSlopeKey(CrossSectionSpec& spec, const CrossSlopeKey& key) {
    for (CrossSlopeKey& existing : spec.slopeKeys) {
        if (mp_units::abs(existing.station - key.station) <= kStationMergeTol) {
            existing = key;
            return;
        }
    }
    const auto pos = std::lower_bound(
        spec.slopeKeys.begin(),
        spec.slopeKeys.end(),
        key.station,
        [](const CrossSlopeKey& item, units::Station st) {
            return item.station < st;
        });
    spec.slopeKeys.insert(pos, key);
}

bool removeCrossSlopeKey(CrossSectionSpec& spec, std::size_t index) {
    if (index >= spec.slopeKeys.size()) {
        return false;
    }
    spec.slopeKeys.erase(
        spec.slopeKeys.begin() + static_cast<std::ptrdiff_t>(index));
    return true;
}

CrossSlopeSample sampleCrossSlope(
    const CrossSectionSpec& spec,
    units::Station station) noexcept
{
    const auto& keys = spec.slopeKeys;
    if (keys.empty()) {
        return CrossSlopeSample{kDefaultCrownSlope, kDefaultCrownSlope};
    }
    if (keys.size() == 1 || station <= keys.front().station) {
        return CrossSlopeSample{keys.front().leftSlope, keys.front().rightSlope};
    }
    if (station >= keys.back().station) {
        return CrossSlopeSample{keys.back().leftSlope, keys.back().rightSlope};
    }

    for (std::size_t i = 0; i + 1 != keys.size(); ++i) {
        const CrossSlopeKey& a = keys[i];
        const CrossSlopeKey& b = keys[i + 1];
        if (station > b.station) continue;
        const units::Length span = b.station - a.station;
        const double t = (span > 1e-6 * metre)
            ? std::clamp(((station - a.station) / span).numerical_value_in(one), 0.0, 1.0)
            : 0.0;
        return CrossSlopeSample{
            a.leftSlope + t * (b.leftSlope - a.leftSlope),
            a.rightSlope + t * (b.rightSlope - a.rightSlope)
        };
    }
    return CrossSlopeSample{keys.back().leftSlope, keys.back().rightSlope};
}

void evaluateCrossSection(
    const CrossSectionSpec& spec,
    const curve2d::Sample& horizontalSample,
    units::Elevation refZ,
    SideStripSample& outLeft,
    SideStripSample& outRight)
{
    const CrossSlopeSample slope = sampleCrossSlope(spec, horizontalSample.station);
    evaluateSide(spec.leftBands, horizontalSample, refZ, +1.0, slope.left, outLeft);
    evaluateSide(spec.rightBands, horizontalSample, refZ, -1.0, slope.right, outRight);
}

} // namespace crosssection
