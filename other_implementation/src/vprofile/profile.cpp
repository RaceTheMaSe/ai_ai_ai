#include <mp-units/math.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vprofile/profile.hpp>

namespace vprofile
{
namespace
{

using mp_units::one;
using mp_units::si::metre;

constexpr units::Length kStationMergeTol = 1e-3 * metre;

double toM(units::Length v) noexcept
{
    return (v / (1.0 * metre)).numerical_value_in(one);
}

double stationM(units::Station s) noexcept
{
    return (s.quantity_from(units::origin::station) / (1.0 * metre)).numerical_value_in(one);
}

double elevM(units::Elevation z) noexcept
{
    return (z.quantity_from(units::origin::elevation) / (1.0 * metre)).numerical_value_in(one);
}

} // namespace

void upsertVerticalVertex(ProfileSpec& spec, const VerticalVertex& vertex)
{
    for (VerticalVertex& existing : spec.vertices)
    {
        if (mp_units::abs(existing.station - vertex.station) <= kStationMergeTol)
        {
            existing = vertex;
            return;
        }
    }
    const auto pos = std::lower_bound(
        spec.vertices.begin(),
        spec.vertices.end(),
        vertex.station,
        [](const VerticalVertex& item, units::Station st) {
            return item.station < st;
        });
    spec.vertices.insert(pos, vertex);
}

bool removeVerticalVertex(ProfileSpec& spec, std::size_t index)
{
    if (index >= spec.vertices.size())
    {
        return false;
    }
    spec.vertices.erase(
        spec.vertices.begin() + static_cast<std::ptrdiff_t>(index));
    return true;
}

std::vector<ElevationSpan> compileProfile(const ProfileSpec& spec)
{
    std::vector<ElevationSpan> spans;
    const auto&                verts = spec.vertices;
    if (verts.size() < 2)
    {
        return spans;
    }

    const std::size_t   count = verts.size();
    std::vector<double> legLen(count - 1, 0.0);
    std::vector<double> legGrade(count - 1, 0.0);
    for (std::size_t i = 0; i + 1 != count; ++i)
    {
        const double ds = std::max(
            1e-6, stationM(verts[i + 1].station) - stationM(verts[i].station));
        legLen[i]   = ds;
        legGrade[i] = (elevM(verts[i + 1].elevation) - elevM(verts[i].elevation)) / ds;
    }

    std::vector<double> tangent(count, 0.0);
    for (std::size_t i = 1; i + 1 != count; ++i)
    {
        const double dg = std::abs(legGrade[i] - legGrade[i - 1]);
        const double H  = std::max(0.0, toM(verts[i].radius));
        tangent[i]      = 0.5 * H * dg;
    }

    for (std::size_t i = 0; i + 1 != count; ++i)
    {
        const double sumT = tangent[i] + tangent[i + 1];
        if (sumT > legLen[i] && sumT > 1e-9)
        {
            const double scale = legLen[i] / sumT;
            tangent[i] *= scale;
            tangent[i + 1] *= scale;
        }
    }
    double cursorS  = stationM(verts.front().station);
    double cursorZ  = elevM(verts.front().elevation);
    auto   emitSpan = [&](double lenM, double b, double c) {
        if (lenM <= 1e-4) return;
        spans.push_back(ElevationSpan{
            units::origin::station + cursorS * metre,
            lenM * metre,
            units::origin::elevation + cursorZ * metre,
            b,
            c});
        cursorZ += b * lenM + c * lenM * lenM;
        cursorS += lenM;
    };

    for (std::size_t i = 1; i + 1 != count; ++i)
    {
        const double pviS = stationM(verts[i].station);
        const double bvcS = pviS - tangent[i];
        emitSpan(bvcS - cursorS, legGrade[i - 1], 0.0);

        const double curveLen = 2.0 * tangent[i];
        if (curveLen > 1e-4)
        {
            const double dg = legGrade[i] - legGrade[i - 1];
            emitSpan(curveLen, legGrade[i - 1], dg / (2.0 * curveLen));
        }
    }

    // Round the final PVI into the level post-profile runout (g_out = 0)
    // when the user specifies a non-zero radius H on the last PVI.
    const double lastGrade = legGrade.back();
    const double endH      = std::max(0.0, toM(verts.back().radius));
    const double endT      = std::min(0.5 * legLen.back(), 0.5 * endH * std::abs(lastGrade));
    const double endS      = stationM(verts.back().station);
    if (endT > 1e-4 && std::abs(lastGrade) > 1e-6)
    {
        emitSpan((endS - endT) - cursorS, lastGrade, 0.0);
        const double curveLen = 2.0 * endT;
        emitSpan(curveLen, lastGrade, (-lastGrade) / (2.0 * curveLen));
    }
    else
    {
        emitSpan(endS - cursorS, lastGrade, 0.0);
    }
    return spans;
}
ElevationSample sampleElevation(
    const ProfileSpec& spec,
    units::Station station,
    units::Elevation fallbackElevation)
{
    if (spec.vertices.empty()) {
        return ElevationSample{fallbackElevation, 0.0};
    }
    if (spec.vertices.size() == 1 || station <= spec.vertices.front().station) {
        return ElevationSample{spec.vertices.front().elevation, 0.0};
    }

    const std::vector<ElevationSpan> spans = compileProfile(spec);
    if (spans.empty()) {
        return ElevationSample{spec.vertices.back().elevation, 0.0};
    }

    const double s = stationM(station);
    for (const ElevationSpan& sp : spans) {
        const double s0 = stationM(sp.startStation);
        const double s1 = s0 + toM(sp.length);
        if (s > s1) continue;
        const double u = std::clamp(s - s0, 0.0, toM(sp.length));
        const double z = elevM(sp.a) + sp.b * u + sp.c * u * u;
        return ElevationSample{
            units::origin::elevation + z * metre,
            sp.b + 2.0 * sp.c * u
        };
    }

    const ElevationSpan& last = spans.back();
    const double len = toM(last.length);
    const double endZ = elevM(last.a) + last.b * len + last.c * len * len;
    return ElevationSample{
        units::origin::elevation + endZ * metre,
        last.b + 2.0 * last.c * len
    };
}

} // namespace vprofile
