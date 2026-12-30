// Headless regression suite exercising:
//   1. geo::SpatialReference / GeoPoint round-trips (WGS84 EPSG:4326 <-> LTP EPSG:9837)
//   2. fit2d::bridgeBoundaryStates (coincident, collinear, G1 biarc, G2 3-clothoid, overlap)
//   3. app::Project OSM ingest, shared-node splitting, corridor promotion, and Undo/Redo
//   4. ElementChain append, split -> merge coalescing round-trip, and G2 gap bridging
#include <mp-units/math.h>

#include <app/project.hpp>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fit2d/connect.hpp>
#include <fstream>
#include <geo/spatial.hpp>
#include <geom/point.hpp>
#include <iostream>
#include <optional>
#include <string>
#include <units/quantity.hpp>
#include <variant>
#include <vector>

namespace
{

using mp_units::one;
using mp_units::angular::degree;
using mp_units::angular::radian;
using mp_units::si::metre;

int gFailures = 0;

void require(bool condition, const char* expr, int line)
{
    if (!condition)
    {
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
        ++gFailures;
    }
}

#define CHECK(cond) require((cond), #cond, __LINE__)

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

double lengthM(units::Length len) noexcept
{
    return (len / (1.0 * metre)).numerical_value_in(one);
}

geom::Point2 pt(double e, double n) noexcept
{
    return geom::Point2{
        units::origin::east + e * metre,
        units::origin::north + n * metre};
}

fit2d::BoundaryState evaluateEndOfBridge(
    const fit2d::BoundaryState&            start,
    const std::vector<fit2d::ElementSpec>& specs)
{
    const auto elems = fit2d::materializeElements(
        start.origin, start.heading, specs, 8.0 * metre);
    if (elems.empty())
    {
        return start;
    }
    const curve2d::Sample end = elems.back().evaluate(elems.back().length);
    return fit2d::BoundaryState{end.frame.origin, end.heading, end.curvature};
}

void testGeodesyRoundTrip()
{
    const auto                  wgs84 = geo::SpatialReference::wgs84();
    const geo::GeographicCoords anchor{
        units::origin::latitude + 49.0134 * degree,
        units::origin::longitude + 12.1016 * degree,
        units::origin::elevation + 340.0 * metre};
    const auto ltp = geo::SpatialReference::createLocalTangentPlane(anchor);
    CHECK(wgs84->isGeographic());
    CHECK(ltp->isProjected());

    const geo::GeoPoint sample(
        wgs84,
        geo::GeographicCoords{
            units::origin::latitude + 49.0180 * degree,
            units::origin::longitude + 12.1090 * degree,
            units::origin::elevation + 355.0 * metre});

    const geo::GeoPoint local = sample.transform(ltp);
    CHECK(local.toLocalPoint3().has_value());

    const geo::GeoPoint roundTrip = local.transform(wgs84);
    const auto*         rt        = std::get_if<geo::GeographicCoords>(&roundTrip.coords());
    CHECK(rt != nullptr);
    if (rt != nullptr)
    {
        const double dLat =
            (mp_units::abs(rt->lat - (units::origin::latitude + 49.0180 * degree)) / degree)
                .numerical_value_in(one);
        const double dLon =
            (mp_units::abs(rt->lon - (units::origin::longitude + 12.1090 * degree)) / degree)
                .numerical_value_in(one);
        CHECK(dLat < 1e-8);
        CHECK(dLon < 1e-8);
    }
}

void testBridgeConnectors()
{
    // 1. Coincident endpoints yield an empty connector.
    const fit2d::BoundaryState a{
        pt(10.0, 20.0),
        units::origin::heading + 0.3 * radian,
        0.01 * (radian / metre)};
    const auto sameRes = fit2d::bridgeBoundaryStates(a, a);
    CHECK(sameRes.status == fit2d::BridgeStatus::Connected);
    CHECK(sameRes.achievedContinuity == fit2d::BridgeContinuity::G2);
    CHECK(sameRes.specs.empty());

    // 2. Collinear straight gap yields a single Line.
    const fit2d::BoundaryState lineStart{
        pt(0.0, 0.0),
        units::origin::heading + 0.0 * radian,
        0.0 * (radian / metre)};
    const fit2d::BoundaryState lineEnd{
        pt(50.0, 0.0),
        units::origin::heading + 0.0 * radian,
        0.0 * (radian / metre)};
    const auto lineRes = fit2d::bridgeBoundaryStates(lineStart, lineEnd);
    CHECK(lineRes.status == fit2d::BridgeStatus::Connected);
    CHECK(lineRes.specs.size() == 1);
    CHECK(lineRes.specs.front().kind == fit2d::SegmentKind::Line);

    // 3. G1 equal-distance biarc matches position and heading.
    const fit2d::BoundaryState g1End{
        pt(60.0, 18.0),
        units::origin::heading + 0.45 * radian,
        0.0 * (radian / metre)};
    const auto g1Res = fit2d::bridgeBoundaryStates(
        lineStart, g1End, fit2d::defaultBridgeOptions(fit2d::BridgeContinuity::G1));
    CHECK(g1Res.status == fit2d::BridgeStatus::Connected);
    CHECK(g1Res.achievedContinuity == fit2d::BridgeContinuity::G1);
    const auto g1Reached = evaluateEndOfBridge(lineStart, g1Res.specs);
    CHECK(std::hypot(eastM(g1Reached.origin) - 60.0, northM(g1Reached.origin) - 18.0) < 1e-2);
    CHECK(std::abs(headingRad(g1Reached.heading) - 0.45) < 1e-3);

    // 4. G2 3-clothoid Hermite bridge matches position, heading, and non-zero curvature.
    const fit2d::BoundaryState g2Start{
        pt(0.0, 0.0),
        units::origin::heading + 0.0 * radian,
        0.005 * (radian / metre)};
    const fit2d::BoundaryState g2End{
        pt(70.0, 16.0),
        units::origin::heading + 0.35 * radian,
        -0.004 * (radian / metre)};
    auto g2Opts            = fit2d::defaultBridgeOptions(fit2d::BridgeContinuity::G2);
    g2Opts.allowG1Fallback = false;
    const auto g2Res       = fit2d::bridgeBoundaryStates(g2Start, g2End, g2Opts);
    CHECK(g2Res.status == fit2d::BridgeStatus::Connected);
    CHECK(g2Res.achievedContinuity == fit2d::BridgeContinuity::G2);
    const auto g2Reached = evaluateEndOfBridge(g2Start, g2Res.specs);
    CHECK(std::hypot(eastM(g2Reached.origin) - 70.0, northM(g2Reached.origin) - 16.0) < 1e-2);
    CHECK(std::abs(headingRad(g2Reached.heading) - 0.35) < 1e-3);
    CHECK(std::abs(curvatureInvM(g2Reached.curvature) - (-0.004)) < 1e-4);

    // 5. Overlapping ends along the same heading are rejected explicitly.
    const fit2d::BoundaryState behind{
        pt(-25.0, 0.0),
        units::origin::heading + 0.0 * radian,
        0.0 * (radian / metre)};
    const auto overlapRes = fit2d::bridgeBoundaryStates(lineStart, behind);
    CHECK(overlapRes.status == fit2d::BridgeStatus::OverlappingEnds);
}

void testProjectOsmPromotionAndUndo()
{
    // Minimal synthetic T-junction .osm clip (not from any real survey dataset).
    const std::filesystem::path tmpOsm =
        std::filesystem::temp_directory_path() / "coordline_core_checks.osm";
    {
        std::ofstream out(tmpOsm);
        out << "<?xml version='1.0' encoding='UTF-8'?>\n"
            << "<osm version='0.6' generator='core_checks'>\n"
            << "  <node id='1' lat='49.01300' lon='12.10100'/>\n"
            << "  <node id='2' lat='49.01300' lon='12.10200'/>\n"
            << "  <node id='3' lat='49.01300' lon='12.10300'/>\n"
            << "  <node id='4' lat='49.01380' lon='12.10200'/>\n"
            << "  <way id='100'>\n"
            << "    <nd ref='1'/><nd ref='2'/><nd ref='3'/>\n"
            << "    <tag k='highway' v='residential'/>\n"
            << "  </way>\n"
            << "  <way id='101'>\n"
            << "    <nd ref='2'/><nd ref='4'/>\n"
            << "    <tag k='highway' v='service'/>\n"
            << "  </way>\n"
            << "</osm>\n";
    }

    app::Project       project;
    const app::LayerId layerId = project.importOsmLayer(tmpOsm, fit2d::SourcePreset::Osm);
    std::filesystem::remove(tmpOsm);

    const app::ReferenceLayer* layer = project.findLayer(layerId);
    CHECK(layer != nullptr);
    // Through-way 100 splits at shared junction node 2 -> 2 edges + 1 edge from way 101 = 3.
    CHECK(layer != nullptr && layer->edges.size() == 3);

    const auto promotedId = project.promoteEdgeToCorridor(layerId, 0);
    CHECK(promotedId.has_value());
    if (promotedId)
    {
        const auto snapAfter = project.snapshots().load();
        const auto st        = snapAfter->find(*promotedId);
        CHECK(st != nullptr && st->elementChain != nullptr);
        CHECK(st != nullptr && st->externalRef.has_value());
        CHECK(st != nullptr && st->externalRef->externalId == "100");

        // Undo removes the promoted corridor; Redo restores it with the same CorridorId.
        CHECK(project.session().undo());
        CHECK(project.snapshots().load()->find(*promotedId) == nullptr);
        CHECK(project.session().redo());
        CHECK(project.snapshots().load()->find(*promotedId) != nullptr);
    }

    // PiChain -> ElementChain promotion round-trips cleanly via Undo/Redo.
    const doc::CorridorId piCorridor = project.document().nextCorridorId();
    project.session().insertVertex(piCorridor, 0, pt(0.0, 0.0), 80.0 * metre, 0.0 * metre);
    project.session().insertVertex(piCorridor, 1, pt(150.0, 0.0), 80.0 * metre, 40.0 * metre);
    project.session().insertVertex(piCorridor, 2, pt(150.0, 150.0), 80.0 * metre, 0.0 * metre);

    CHECK(project.promotePiCorridorToElements(piCorridor));
    CHECK(project.snapshots().load()->find(piCorridor)->elementChain != nullptr);
    CHECK(project.session().undo());
    CHECK(project.snapshots().load()->find(piCorridor)->vertices != nullptr);
    CHECK(project.session().redo());
    CHECK(project.snapshots().load()->find(piCorridor)->elementChain != nullptr);
}

void testProfilesAndCrossSections()
{
    // 1. Textbook 3-PVI crest (Kuppe): 0->20 m in 30 m (g = +2/3), then flat.
    //    With H = 45 m, L_v = H * |dg| = 30 m (T_v = 15 m), external offset f = 2.5 m.
    vprofile::ProfileSpec vp{};
    vprofile::upsertVerticalVertex(vp, vprofile::VerticalVertex{units::origin::station + 0.0 * metre, units::origin::elevation + 0.0 * metre, 0.0 * metre});
    vprofile::upsertVerticalVertex(vp, vprofile::VerticalVertex{units::origin::station + 30.0 * metre, units::origin::elevation + 20.0 * metre, 45.0 * metre});
    vprofile::upsertVerticalVertex(vp, vprofile::VerticalVertex{units::origin::station + 80.0 * metre, units::origin::elevation + 20.0 * metre, 0.0 * metre});

    const units::Elevation fallback = units::origin::elevation + 0.0 * metre;
    const auto             atCrest  = vprofile::sampleElevation(
        vp, units::origin::station + 30.0 * metre, fallback);
    const auto atExit = vprofile::sampleElevation(
        vp, units::origin::station + 45.0 * metre, fallback);

    const double zCrest =
        (atCrest.elevation.quantity_from(units::origin::elevation) / (1.0 * metre))
            .numerical_value_in(one);
    const double zExit =
        (atExit.elevation.quantity_from(units::origin::elevation) / (1.0 * metre))
            .numerical_value_in(one);
    CHECK(std::abs(zCrest - 17.5) < 1e-6);
    CHECK(std::abs(zExit - 20.0) < 1e-6);
    CHECK(std::abs(atExit.grade) < 1e-6);
    // 2. Left turn (kappa > 0) banks down on inner left (-t) and up on outer right (+t).
    const auto bank = crosssection::slopeForCurvature(0.005 * (radian / metre));
    CHECK(bank.left.numerical_value_in(one) < -0.06);
    CHECK(bank.right.numerical_value_in(one) > 0.06);

    // 3. Free-station cross-slope key sorts independently of horizontal elements.
    auto xsec = crosssection::makeTemplate(
        crosssection::CrossSectionTemplate::RuralSingleCarriageway);
    crosssection::upsertCrossSlopeKey(xsec, crosssection::CrossSlopeKey{units::origin::station + 50.0 * metre, bank.left, bank.right});
    const auto mid = crosssection::sampleCrossSlope(
        xsec, units::origin::station + 25.0 * metre);
    CHECK(std::abs(mid.left.numerical_value_in(one) - (-0.0475)) < 1e-6);
    CHECK(std::abs(mid.right.numerical_value_in(one) - 0.0225) < 1e-6);
}

void testElementChainAppendSplitMerge()
{
    app::Project          project;
    const doc::CorridorId chainId = project.document().nextCorridorId();
    doc::ElementChain     seed{};
    seed.startOrigin  = pt(0.0, 0.0);
    seed.startHeading = units::origin::heading + 0.0 * radian;
    seed.specs.push_back(fit2d::ElementSpec{
        fit2d::SegmentKind::Line,
        40.0 * metre,
        0.0 * (radian / metre),
        0.0 * (radian / metre)});
    project.document().setSource(chainId, doc::CorridorSource{std::move(seed)});
    project.snapshots().publish(project.document().buildSnapshot());
    // Append entry Clothoid (0 -> 0.01 rad/m) and circular Arc (R = 100 m).
    CHECK(project.appendElementToChain(
        chainId,
        fit2d::ElementSpec{
            fit2d::SegmentKind::Clothoid,
            30.0 * metre,
            0.0 * (radian / metre),
            0.01 * (radian / metre)}));
    CHECK(project.appendElementToChain(
        chainId,
        fit2d::ElementSpec{
            fit2d::SegmentKind::Arc,
            50.0 * metre,
            0.01 * (radian / metre),
            0.01 * (radian / metre)}));
    auto st = project.snapshots().load()->find(chainId);
    CHECK(st != nullptr && st->elementChain != nullptr && st->elementChain->specs.size() == 3);
    CHECK(st != nullptr && st->seams.size() == 2);
    CHECK(st != nullptr && st->seams[0] == doc::SeamContinuity::G2);
    CHECK(st != nullptr && st->seams[1] == doc::SeamContinuity::G2);
    // Split inside the entry Clothoid (index 1, u = 12 m) -> 2 ElementChain corridors.
    const auto rightHalfId = project.splitElementChain(chainId, 1, 12.0 * metre);
    CHECK(rightHalfId.has_value());
    if (rightHalfId)
    {
        const auto leftSt  = project.snapshots().load()->find(chainId);
        const auto rightSt = project.snapshots().load()->find(*rightHalfId);
        CHECK(leftSt != nullptr && leftSt->elementChain->specs.size() == 2);
        CHECK(rightSt != nullptr && rightSt->elementChain->specs.size() == 2);
        // Immediately merge the two halves back: split clothoid halves coalesce to 3 specs.
        const auto rejoin = project.mergeElementChains(chainId, *rightHalfId);
        CHECK(rejoin.status == fit2d::BridgeStatus::Connected);
        CHECK(rejoin.achievedContinuity == fit2d::BridgeContinuity::G2);
        CHECK(rejoin.specs.empty());
        CHECK(project.snapshots().load()->find(*rightHalfId) == nullptr);
        const auto mergedSt = project.snapshots().load()->find(chainId);
        CHECK(mergedSt != nullptr && mergedSt->elementChain->specs.size() == 3);
        CHECK(std::abs(lengthM(mergedSt->elementChain->specs[1].length) - 30.0) < 1e-6);
        // One Undo reverts the whole merge gesture (restoring both corridors).
        CHECK(project.session().undo());
        CHECK(project.snapshots().load()->find(*rightHalfId) != nullptr);
        CHECK(project.session().redo());
        CHECK(project.snapshots().load()->find(*rightHalfId) == nullptr);
    }
    // Merge two separated ElementChain corridors across a gap with G2 3-clothoid bridge.
    const doc::CorridorId segA = project.document().nextCorridorId();
    const doc::CorridorId segB = project.document().nextCorridorId();
    doc::ElementChain     chainA{};
    chainA.startOrigin  = pt(0.0, 200.0);
    chainA.startHeading = units::origin::heading + 0.0 * radian;
    chainA.specs.push_back(fit2d::ElementSpec{
        fit2d::SegmentKind::Arc,
        25.0 * metre,
        0.004 * (radian / metre),
        0.004 * (radian / metre)});
    doc::ElementChain chainB{};
    chainB.startOrigin  = pt(95.0, 218.0);
    chainB.startHeading = units::origin::heading + 0.30 * radian;
    chainB.specs.push_back(fit2d::ElementSpec{
        fit2d::SegmentKind::Arc,
        25.0 * metre,
        -0.003 * (radian / metre),
        -0.003 * (radian / metre)});
    project.document().setSource(segA, doc::CorridorSource{std::move(chainA)});
    project.document().setSource(segB, doc::CorridorSource{std::move(chainB)});
    project.snapshots().publish(project.document().buildSnapshot());
    auto bridgeOpts            = fit2d::defaultBridgeOptions(fit2d::BridgeContinuity::G2);
    bridgeOpts.allowG1Fallback = false;
    const auto g2Merge         = project.mergeElementChains(segA, segB, bridgeOpts);
    CHECK(g2Merge.status == fit2d::BridgeStatus::Connected);
    CHECK(g2Merge.achievedContinuity == fit2d::BridgeContinuity::G2);
    CHECK(!g2Merge.specs.empty());
    CHECK(project.snapshots().load()->find(segB) == nullptr);
    const auto mergedGapSt = project.snapshots().load()->find(segA);
    CHECK(mergedGapSt != nullptr && mergedGapSt->compiled != nullptr);
    if (mergedGapSt && mergedGapSt->compiled)
    {
        const auto&           lastEl = mergedGapSt->compiled->elements.back();
        const curve2d::Sample endSmp = lastEl.evaluate(lastEl.length);
        // Expected end matches chainB's end: 25 m arc at k = -0.003 from (95, 218, hdg = 0.30).
        const std::vector<fit2d::ElementSpec> refSpecsB{
            fit2d::ElementSpec{
                fit2d::SegmentKind::Arc,
                25.0 * metre,
                -0.003 * (radian / metre),
                -0.003 * (radian / metre)}};
        const auto refB = fit2d::materializeElements(
            pt(95.0, 218.0),
            units::origin::heading + 0.30 * radian,
            refSpecsB,
            8.0 * metre);

        const curve2d::Sample refEnd = refB.back().evaluate(refB.back().length);
        CHECK(std::hypot(
                  eastM(endSmp.frame.origin) - eastM(refEnd.frame.origin),
                  northM(endSmp.frame.origin) - northM(refEnd.frame.origin)) < 2e-2);
    }
}

void testMaterialPatchesAndUndo()
{
    app::Project          project;
    const doc::CorridorId cid = project.document().nextCorridorId();

    doc::ElementChain seed{};
    seed.startOrigin  = pt(0.0, 0.0);
    seed.startHeading = units::origin::heading + 0.0 * radian;
    seed.specs.push_back(fit2d::ElementSpec{
        fit2d::SegmentKind::Line,
        120.0 * metre,
        0.0 * (radian / metre),
        0.0 * (radian / metre)});
    project.document().setSource(cid, doc::CorridorSource{std::move(seed)});
    project.snapshots().publish(project.document().buildSnapshot());

    CHECK(project.setCorridorCrossSection(
        cid,
        crosssection::makeTemplate(
            crosssection::CrossSectionTemplate::RuralSingleCarriageway)));
    // Paint full-width Asphalt [10 m, 90 m], then override left lane 0 with Cobblestone [30 m, 60 m].
    crosssection::SurfacePatch basePatch{};
    basePatch.sStart = units::origin::station + 10.0 * metre;
    basePatch.sEnd = units::origin::station + 90.0 * metre;
    basePatch.material = crosssection::SurfaceMaterial::Asphalt;
    CHECK(project.assignCorridorMaterial(cid, basePatch));

    crosssection::SurfacePatch lanePatch{};
    lanePatch.sStart = units::origin::station + 60.0 * metre; // Intentionally reversed order
    lanePatch.sEnd = units::origin::station + 30.0 * metre;
    lanePatch.hasLateralFilter = true;
    lanePatch.byLaneIndex = true;
    lanePatch.leftSide = true;
    lanePatch.firstBand = 0;
    lanePatch.lastBand = 0;
    lanePatch.material = crosssection::SurfaceMaterial::Cobblestone;
    CHECK(project.assignCorridorMaterial(cid, lanePatch));

    const auto snap = project.snapshots().load();
    CHECK(snap != nullptr && snap->dirtySpans.size() == 1);
    if (snap && !snap->dirtySpans.empty()) {
        const double s0 =
            (snap->dirtySpans.front().start.quantity_from(units::origin::station) / (1.0 * metre))
                .numerical_value_in(one);
        const double s1 =
            (snap->dirtySpans.front().end.quantity_from(units::origin::station) / (1.0 * metre))
                .numerical_value_in(one);
        CHECK(std::abs(s0 - 30.0) < 1e-6);
        CHECK(std::abs(s1 - 60.0) < 1e-6);
    }
    const auto st = snap ? snap->find(cid) : nullptr;
    CHECK(st != nullptr && st->materialPatches != nullptr && st->materialPatches->size() == 2);
    CHECK(st != nullptr && st->materialPatches->back().material ==
          crosssection::SurfaceMaterial::Cobblestone);

    // Swapping the CrossSectionSpec template preserves independent material patches.
    CHECK(project.setCorridorCrossSection(
        cid,
        crosssection::makeTemplate(
            crosssection::CrossSectionTemplate::UrbanTwoLane)));
    const auto afterSwap = project.snapshots().load()->find(cid);
    CHECK(afterSwap != nullptr && afterSwap->materialPatches != nullptr &&
          afterSwap->materialPatches->size() == 2);

    // Clear removes all patches; Undo restores them; Redo clears again.
    CHECK(project.clearCorridorMaterials(cid));
    CHECK(project.snapshots().load()->find(cid)->materialPatches == nullptr);
    CHECK(project.session().undo());
    CHECK(project.snapshots().load()->find(cid)->materialPatches->size() == 2);
    CHECK(project.session().redo());
    CHECK(project.snapshots().load()->find(cid)->materialPatches == nullptr);
}

} // namespace

int main()
{
    testGeodesyRoundTrip();
    testBridgeConnectors();
    testProjectOsmPromotionAndUndo();
    testElementChainAppendSplitMerge();
    testProfilesAndCrossSections();
    testMaterialPatchesAndUndo();
    if (gFailures != 0)
    {
        std::cerr << gFailures << " check(s) failed.\n";
        return EXIT_FAILURE;
    }
    std::cout << "All core checks passed.\n";
    return EXIT_SUCCESS;
}
