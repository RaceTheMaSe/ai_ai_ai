#pragma once
#include <crosssection/profile.hpp>
#include <cstddef>
#include <cstdint>
#include <doc/snapshot.hpp>
#include <geom/point.hpp>
#include <optional>
#include <render/camera_rig.hpp>
#include <render/scene_cache.hpp>
#include <units/quantity.hpp>
#include <variant>
#include <vector>
#include <viewport/camera.hpp>

namespace render
{

// Active editing layer controlling which viewport handles and drag rules apply.
// Equivalent domain terms:
// - Horizontal: German "Lageplan" / OpenDRIVE <planView>
// - Longitudinal: German "Höhenplan" / OpenDRIVE <elevationProfile>
// - CrossSection: German "Querschnitt & Querneigung" / OpenDRIVE <lanes> + <lateralProfile>
// - Span: Parametric (s, t) region selection for surface materials / markings
enum class EditDomain : std::uint8_t
{
    Horizontal,
    Longitudinal,
    CrossSection,
    Span
};

enum class CrossSectionSide : std::uint8_t
{
    Left, // +frame.left (OpenDRIVE positive lane IDs)
    Right // -frame.left (OpenDRIVE negative lane IDs)
};

// Semantic lane selection resolved dynamically from band widths at station s.
struct LaneRange
{
    CrossSectionSide side      = CrossSectionSide::Left;
    std::size_t      firstBand = 0; // Inner-to-outer index (0 = closest to t = 0)
    std::size_t      lastBand  = 0; // Inclusive
};

// Raw signed metric offset interval from the reference line t = 0
// (+t along +frame.left, -t along -frame.left).
struct OffsetRange
{
    units::Length tMin{};
    units::Length tMax{};
};

using LateralSelection = std::variant<LaneRange, OffsetRange>;

// Curvilinear surface patch (sStart..sEnd) x optional lateral filter.
// Unset `lateral` covers the full width across both sides.
struct SurfaceRegion
{
    doc::CorridorId                 corridorId = 0;
    units::Station                  sStart{};
    units::Station                  sEnd{};
    std::optional<LateralSelection> lateral;
};
enum class HandleKind : std::uint8_t
{
    VerticalPvi,    // Longitudinal PVI (elevation z; Shift slides station s)
    SlopeCenter,    // Cross-slope key anchor on centerline (Shift slides station s)
    SlopeLeftWing,  // Left outer-edge banking handle (Alt decouples from right wing)
    SlopeRightWing, // Right outer-edge banking handle (Alt decouples from left wing)
    SpanStart,      // Region start station bracket sStart
    SpanEnd         // Region end station bracket sEnd
};

// Mode-filtered 3D gizmo handle projected into screen space for picking & drawing.
struct HandleDescriptor
{
    HandleKind      kind       = HandleKind::VerticalPvi;
    doc::CorridorId corridorId = 0;
    std::size_t     itemIndex  = 0; // Index into verticalProfile->vertices or slopeKeys
    geom::Point3    worldPos{};
    units::Station  station{};
    units::Length   leverArm{}; // Lateral distance from t = 0 for wing slope handles
    std::uint32_t   rgba = 0xffffffffu;
};

// Resolves any LateralSelection (semantic LaneRange or raw OffsetRange) into
// signed metric [t0, t1] bounds (+t left, -t right) against `spec`.
std::optional<OffsetRange> resolveLateralSpan(
    const crosssection::CrossSectionSpec& spec,
    const LateralSelection&               selection) noexcept;

// Collects visible 3D handles for the active EditDomain across published corridors.
std::vector<HandleDescriptor> buildHandles(
    const doc::Snapshot&                snapshot,
    EditDomain                          domain,
    geom::Point3                        anchor,
    const std::optional<SurfaceRegion>& activeRegion = std::nullopt);

// Picks the closest handle in screen pixels (works identically in Plan2D and Orbit3D).
std::optional<HandleDescriptor> pickHandle(
    const std::vector<HandleDescriptor>& handles,
    const viewport::Camera&              camera,
    ViewportSize                         viewportSize,
    double                               cursorXPx,
    double                               cursorYPx,
    double                               tolerancePx = 12.0);

// Solves the closest elevation along the vertical line through (east, north) to `ray`
// so dragging PVI or banking-wing handles up/down stays numerically well-behaved in 3D.
std::optional<units::Elevation> intersectVerticalAxis(
    const viewport::Ray3& ray,
    geom::Point2          axisXY) noexcept;

// Emits anchor-relative diamond gizmo lines for all visible handles.
std::vector<RenderVertex> buildHandleLines(
    const std::vector<HandleDescriptor>& handles,
    geom::Point3                         anchor,
    double                               metresPerPixel,
    const config::SettingsRegistry&      settings);

// Emits anchor-relative GL_TRIANGLES highlighting the active (s, t) SurfaceRegion
// over the corridor's elevated cross-section (works for both LaneRange and OffsetRange).
std::vector<RenderVertex> buildRegionHighlight(
    const doc::Snapshot&                snapshot,
    const std::optional<SurfaceRegion>& region,
    geom::Point3                        anchor,
    const config::SettingsRegistry&     settings);

} // namespace render
