#include <mp-units/math.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <curve2d/project.hpp>
#include <fit2d/pipeline.hpp>
#include <limits>
#include <utility>
#include <vector>

namespace fit2d
{
namespace
{

using mp_units::one;
using mp_units::angular::radian;
using mp_units::si::metre;

struct SamplePt
{
    double s = 0.0;
    double e = 0.0;
    double n = 0.0;
    double k = 0.0;
};

double eastM(geom::Point2 p) noexcept
{
    return (p.east.quantity_from(units::origin::east) / (1.0 * metre)).numerical_value_in(one);
}

double northM(geom::Point2 p) noexcept
{
    return (p.north.quantity_from(units::origin::north) / (1.0 * metre)).numerical_value_in(one);
}

geom::Point2 pointFromM(double e, double n) noexcept
{
    return geom::Point2{
        units::origin::east + e * metre,
        units::origin::north + n * metre};
}

std::vector<SamplePt> resampleUniform(std::span<const geom::Point2> raw, double stepM)
{
    std::vector<SamplePt> out;
    if (raw.size() < 2 || stepM <= 1e-4) return out;

    std::vector<double> cum(raw.size(), 0.0);
    for (std::size_t i = 1; i != raw.size(); ++i)
    {
        const double de = eastM(raw[i]) - eastM(raw[i - 1]);
        const double dn = northM(raw[i]) - northM(raw[i - 1]);
        cum[i]          = cum[i - 1] + std::hypot(de, dn);
    }

    const double total = cum.back();
    if (total <= 1e-4) return out;

    const auto count = std::max<std::size_t>(
        2, static_cast<std::size_t>(std::ceil(total / stepM)) + 1);
    out.reserve(count);

    std::size_t seg = 0;
    for (std::size_t i = 0; i != count; ++i)
    {
        const double s = (i + 1 == count) ? total : (static_cast<double>(i) / static_cast<double>(count - 1)) * total;
        while (seg + 2 < cum.size() && cum[seg + 1] < s)
        {
            ++seg;
        }
        const double segLen = std::max(1e-9, cum[seg + 1] - cum[seg]);
        const double t      = std::clamp((s - cum[seg]) / segLen, 0.0, 1.0);
        const double e      = eastM(raw[seg]) + t * (eastM(raw[seg + 1]) - eastM(raw[seg]));
        const double n      = northM(raw[seg]) + t * (northM(raw[seg + 1]) - northM(raw[seg]));
        out.push_back(SamplePt{s, e, n, 0.0});
    }
    return out;
}

double circumCurvature(const SamplePt& a, const SamplePt& m, const SamplePt& b) noexcept
{
    const double ax    = m.e - a.e;
    const double ay    = m.n - a.n;
    const double bx    = b.e - m.e;
    const double by    = b.n - m.n;
    const double cx    = b.e - a.e;
    const double cy    = b.n - a.n;
    const double denom = std::hypot(ax, ay) * std::hypot(bx, by) * std::hypot(cx, cy);
    if (denom <= 1e-9) return 0.0;
    const double cross = ax * by - ay * bx;
    return (2.0 * cross) / denom;
}

void estimateWindowCurvature(std::vector<SamplePt>& pts, double halfWinM)
{
    if (pts.size() < 3) return;
    const double ds   = pts.back().s / static_cast<double>(pts.size() - 1);
    const auto   span = std::max<std::size_t>(
        1, static_cast<std::size_t>(std::llround(halfWinM / std::max(1e-4, ds))));

    for (std::size_t i = 0; i != pts.size(); ++i)
    {
        const std::size_t lo = (i > span) ? (i - span) : 0;
        const std::size_t hi = std::min(pts.size() - 1, i + span);
        if (lo == i || hi == i)
        {
            pts[i].k = 0.0;
            continue;
        }
        pts[i].k = circumCurvature(pts[lo], pts[i], pts[hi]);
    }
}

std::vector<ElementSpec> segmentCurvature(
    const std::vector<SamplePt>& pts,
    const PipelineSettings&      cfg)
{
    std::vector<ElementSpec> specs;
    if (pts.size() < 2) return specs;

    const double kLine     = (cfg.lineThreshold / (radian / metre)).numerical_value_in(one);
    const double kTol      = (cfg.plateauTolerance / (radian / metre)).numerical_value_in(one);
    const double minClothM = (cfg.minClothoidLength / (1.0 * metre)).numerical_value_in(one);

    std::vector<int> tag(pts.size(), 0);
    for (std::size_t i = 0; i != pts.size(); ++i)
    {
        const std::size_t prev        = (i > 0) ? (i - 1) : i;
        const std::size_t next        = (i + 1 < pts.size()) ? (i + 1) : i;
        const double      localSpread = std::abs(pts[next].k - pts[prev].k);
        if (std::abs(pts[i].k) <= kLine && localSpread <= kTol)
        {
            tag[i] = 0;
        }
        else if (localSpread <= kTol)
        {
            tag[i] = (pts[i].k >= 0.0) ? 1 : -1;
        }
        else
        {
            tag[i] = 2;
        }
    }

    std::size_t start = 0;
    while (start + 1 < pts.size())
    {
        std::size_t end = start + 1;
        while (end + 1 < pts.size() && tag[end] == tag[start])
        {
            ++end;
        }
        const double lenM = pts[end].s - pts[start].s;
        if (lenM > 1e-3)
        {
            double kSum = 0.0;
            for (std::size_t j = start; j <= end; ++j)
            {
                kSum += pts[j].k;
            }
            const double kMean = kSum / static_cast<double>(end - start + 1);

            if (tag[start] == 0)
            {
                specs.push_back(ElementSpec{
                    SegmentKind::Line, lenM * metre,
                    0.0 * (radian / metre), 0.0 * (radian / metre)});
            }
            else if (tag[start] == 2 && lenM >= minClothM)
            {
                specs.push_back(ElementSpec{
                    SegmentKind::Clothoid, lenM * metre,
                    pts[start].k * (radian / metre),
                    pts[end].k * (radian / metre)});
            }
            else
            {
                const SegmentKind kind =
                    (std::abs(kMean) <= kLine) ? SegmentKind::Line : SegmentKind::Arc;
                const double kVal = (kind == SegmentKind::Line) ? 0.0 : kMean;
                specs.push_back(ElementSpec{
                    kind, lenM * metre,
                    kVal * (radian / metre), kVal * (radian / metre)});
            }
        }
        start = end;
    }

    for (std::size_t i = 0; i != specs.size(); ++i)
    {
        if (specs[i].kind != SegmentKind::Clothoid) continue;
        if (i > 0 && specs[i - 1].kind != SegmentKind::Clothoid)
        {
            specs[i].startCurvature = specs[i - 1].endCurvature;
        }
        if (i + 1 < specs.size() && specs[i + 1].kind != SegmentKind::Clothoid)
        {
            specs[i].endCurvature = specs[i + 1].startCurvature;
        }
    }
    return specs;
}

// Pins start to raw.front() and rotates + uniformly scales specs so end lands on raw.back().
// Scaling L -> s*L and k -> k/s keeps G1/G2 joins and dimensionless angles (k*L) identical.
void pinEndpoints(
    std::span<const geom::Point2> raw,
    geom::Point2&                 ioOrigin,
    units::Heading&               ioHeading,
    std::vector<ElementSpec>&     ioSpecs)
{
    if (raw.size() < 2 || ioSpecs.empty()) return;

    ioOrigin                 = raw.front();
    const double targetDx    = eastM(raw.back()) - eastM(raw.front());
    const double targetDy    = northM(raw.back()) - northM(raw.front());
    const double targetChord = std::hypot(targetDx, targetDy);
    if (targetChord <= 1e-6) return;

    const auto probe = materializeElements(ioOrigin, ioHeading, ioSpecs, 10.0 * metre);
    if (probe.empty()) return;
    const geom::Point2 fitEnd = probe.back().evaluate(probe.back().length).frame.origin;

    const double fitDx        = eastM(fitEnd) - eastM(ioOrigin);
    const double fitDy        = northM(fitEnd) - northM(ioOrigin);
    const double fitChord     = std::hypot(fitDx, fitDy);
    if (fitChord <= 1e-6) return;

    const double dAngle = std::atan2(targetDy, targetDx) - std::atan2(fitDy, fitDx);
    const double scale  = std::clamp(targetChord / fitChord, 0.5, 2.0);

    ioHeading           = ioHeading + dAngle * radian;
    for (ElementSpec& sp : ioSpecs)
    {
        sp.length         = sp.length * scale;
        sp.startCurvature = sp.startCurvature / scale;
        sp.endCurvature   = sp.endCurvature / scale;
    }
}
struct FitScore
{
    double maxErrM   = 0.0;
    double rmsErrM   = 0.0;
    double objective = std::numeric_limits<double>::infinity();
};

FitScore scoreCandidate(
    std::span<const geom::Point2>        raw,
    const std::vector<curve2d::Element>& elems,
    const PipelineSettings&              cfg)
{
    FitScore out{};
    if (elems.empty() || raw.empty()) return out;

    std::vector<curve2d::Bounds> bounds;
    bounds.reserve(elems.size());
    for (const curve2d::Element& el : elems)
    {
        bounds.push_back(el.bounds(10.0 * metre));
    }

    const units::Length noLimit = std::numeric_limits<double>::infinity() * metre;
    double              sumSq   = 0.0;
    for (const geom::Point2& p : raw)
    {
        const auto hit = curve2d::pickNearest(elems, bounds, p, noLimit);
        if (!hit) continue;
        const double d = (hit->distance / (1.0 * metre)).numerical_value_in(one);
        out.maxErrM    = std::max(out.maxErrM, d);
        sumSq += d * d;
    }
    out.rmsErrM           = std::sqrt(sumSq / static_cast<double>(raw.size()));

    const double clothPen = (cfg.clothoidPenalty / (1.0 * metre)).numerical_value_in(one);
    const double arcPen   = (cfg.arcPenalty / (1.0 * metre)).numerical_value_in(one);
    double       penalty  = 0.0;
    for (const curve2d::Element& el : elems)
    {
        const bool hasDk = mp_units::abs(el.curvatureRate) > 1e-12 * (radian / (metre * metre));
        const bool hasK  = mp_units::abs(el.startCurvature) > 1e-12 * (radian / metre);
        if (hasDk) penalty += clothPen;
        else if (hasK)
            penalty += arcPen;
    }
    out.objective = out.rmsErrM + penalty;
    return out;
}

geom::Point2 estimateStartOrigin(const std::vector<SamplePt>& pts) noexcept
{
    return pointFromM(pts.front().e, pts.front().n);
}

units::Heading estimateStartHeading(const std::vector<SamplePt>& pts, double halfWinM) noexcept
{
    std::size_t look = 1;
    while (look + 1 < pts.size() && pts[look].s < std::max(2.0, halfWinM))
    {
        ++look;
    }
    const double theta = std::atan2(pts[look].n - pts.front().n, pts[look].e - pts.front().e);
    return units::origin::heading + theta * radian;
}

std::vector<ElementSpec> prunePhantomTransitions(
    geom::Point2                  startOrigin,
    units::Heading                startHeading,
    std::vector<ElementSpec>      specs,
    std::span<const geom::Point2> raw,
    const PipelineSettings&       cfg)
{
    const double budgetM   = (cfg.noiseBudget / (1.0 * metre)).numerical_value_in(one);
    const auto   baseElems = materializeElements(startOrigin, startHeading, specs, 10.0 * metre);
    const double baseMax   = scoreCandidate(raw, baseElems, cfg).maxErrM;

    std::size_t idx        = 0;
    while (idx < specs.size())
    {
        if (specs[idx].kind != SegmentKind::Clothoid)
        {
            ++idx;
            continue;
        }
        std::vector<ElementSpec> trial = specs;
        const auto               kMid  = 0.5 * (trial[idx].startCurvature + trial[idx].endCurvature);
        const double             kLine = (cfg.lineThreshold / (radian / metre)).numerical_value_in(one);
        const double             kAbs  = std::abs((kMid / (radian / metre)).numerical_value_in(one));
        if (kAbs <= kLine)
        {
            trial[idx].kind           = SegmentKind::Line;
            trial[idx].startCurvature = 0.0 * (radian / metre);
            trial[idx].endCurvature   = 0.0 * (radian / metre);
        }
        else
        {
            trial[idx].kind           = SegmentKind::Arc;
            trial[idx].startCurvature = kMid;
            trial[idx].endCurvature   = kMid;
        }

        const auto   trialElems = materializeElements(startOrigin, startHeading, trial, 10.0 * metre);
        const double trialMax   = scoreCandidate(raw, trialElems, cfg).maxErrM;
        if (trialMax <= baseMax + budgetM)
        {
            specs = std::move(trial);
        }
        ++idx;
    }
    return specs;
}

} // namespace

PipelineSettings presetSettings(SourcePreset preset)
{
    switch (preset)
    {
        case SourcePreset::Osm:
            return PipelineSettings{
                2.0 * metre,
                15.0 * metre,
                0.60 * metre,
                0.0005 * (radian / metre),
                0.0012 * (radian / metre),
                15.0 * metre,
                0.35 * metre,
                0.10 * metre,
                true};
        case SourcePreset::MobileMapping:
            return PipelineSettings{
                1.0 * metre,
                8.0 * metre,
                0.10 * metre,
                0.0003 * (radian / metre),
                0.0006 * (radian / metre),
                8.0 * metre,
                0.12 * metre,
                0.04 * metre,
                true};
        case SourcePreset::Cad:
            return PipelineSettings{
                0.5 * metre,
                4.0 * metre,
                0.015 * metre,
                0.0001 * (radian / metre),
                0.0002 * (radian / metre),
                3.0 * metre,
                0.03 * metre,
                0.01 * metre,
                true};
    }
    return presetSettings(SourcePreset::Osm);
}

std::vector<curve2d::Element> materializeElements(
    geom::Point2                 startOrigin,
    units::Heading               startHeading,
    std::span<const ElementSpec> specs,
    units::Length                boundsMargin)
{
    (void)boundsMargin;
    std::vector<curve2d::Element> out;
    out.reserve(specs.size());

    geom::Point2   cursor = startOrigin;
    units::Heading hdg    = startHeading;
    units::Station station{};

    for (const ElementSpec& sp : specs)
    {
        if (sp.length <= 1e-4 * metre) continue;
        const units::CurvatureRate rate = (sp.endCurvature - sp.startCurvature) / sp.length;
        const curve2d::Element     el{station, sp.length, cursor, hdg, sp.startCurvature, rate};
        const curve2d::Sample      end = el.evaluate(sp.length);
        out.push_back(el);
        cursor  = end.frame.origin;
        hdg     = end.heading;
        station = end.station;
    }
    return out;
}

PipelineResult fitPolyline(
    std::span<const geom::Point2> rawPoints,
    const PipelineSettings&       settings)
{
    PipelineResult best{};
    if (rawPoints.size() < 2) return best;

    const double                stepM     = std::max(0.1, (settings.resampleStep / (1.0 * metre)).numerical_value_in(one));
    const double                baseWinM  = std::max(1.0, (settings.windowHalfWidth / (1.0 * metre)).numerical_value_in(one));
    const std::array<double, 3> scales    = {0.75, 1.0, 1.4};
    const std::size_t           passCount = settings.multiPass ? scales.size() : 1;

    double bestObj                        = std::numeric_limits<double>::infinity();

    for (std::size_t p = 0; p != passCount; ++p)
    {
        const double          winM    = settings.multiPass ? (baseWinM * scales[p]) : baseWinM;
        std::vector<SamplePt> samples = resampleUniform(rawPoints, stepM);
        if (samples.size() < 3) continue;

        estimateWindowCurvature(samples, winM);
        geom::Point2   startPt  = estimateStartOrigin(samples);
        units::Heading startHdg = estimateStartHeading(samples, winM);

        auto specs              = segmentCurvature(samples, settings);
        pinEndpoints(rawPoints, startPt, startHdg, specs);
        specs = prunePhantomTransitions(startPt, startHdg, std::move(specs), rawPoints, settings);
        pinEndpoints(rawPoints, startPt, startHdg, specs);
        auto           elems = materializeElements(startPt, startHdg, specs, 10.0 * metre);
        const FitScore score = scoreCandidate(rawPoints, elems, settings);

        ++best.passesEvaluated;
        if (score.objective < bestObj)
        {
            bestObj                  = score.objective;
            best.startOrigin         = startPt;
            best.startHeading        = startHdg;
            best.specs               = std::move(specs);
            best.elements            = std::move(elems);
            best.maxError            = score.maxErrM * metre;
            best.rmsError            = score.rmsErrM * metre;
            best.usedWindowHalfWidth = winM * metre;
        }
    }

    if (best.elements.empty())
    {
        const double de   = eastM(rawPoints.back()) - eastM(rawPoints.front());
        const double dn   = northM(rawPoints.back()) - northM(rawPoints.front());
        const double lenM = std::hypot(de, dn);
        if (lenM > 1e-4)
        {
            best.startOrigin  = rawPoints.front();
            best.startHeading = units::origin::heading + std::atan2(dn, de) * radian;
            best.specs.push_back(ElementSpec{
                SegmentKind::Line,
                lenM * metre,
                0.0 * (radian / metre),
                0.0 * (radian / metre)});
            best.elements = materializeElements(
                best.startOrigin, best.startHeading, best.specs, 10.0 * metre);
            best.passesEvaluated = 1;
        }
    }

    return best;
}

} // namespace fit2d
