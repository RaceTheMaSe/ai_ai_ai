#pragma once
#include <cstdint>
#include <optional>

#include <geom/point.hpp>
#include <units/quantity.hpp>
#include <viewport/camera.hpp>

namespace render {

enum class ViewMode : std::uint8_t {
    Plan2D,  // Top-down orthographic plan view (German: "Lageplan")
    Orbit3D  // Perspective orbit around target (3D corridor / profile view)
};

enum class PointerButton : std::uint8_t {
    None   = 0,
    Left   = 1 << 0,
    Middle = 1 << 1,
    Right  = 1 << 2
};

struct ViewportSize {
    double widthPx  = 1.0;
    double heightPx = 1.0;
};

struct PointerInput {
    double xPx = 0.0;
    double yPx = 0.0;
    double dxPx = 0.0;
    double dyPx = 0.0;
    std::uint8_t buttons = 0;
    bool shiftHeld = false;
    bool ctrlHeld  = false;
};
// Framework-independent camera controller shared across Plan2D and Orbit3D modes.
// Equivalent to manipulators in osgGA (Trackball / TerrainManipulator).
class CameraRig {
public:
    CameraRig();

    void setViewMode(ViewMode mode) noexcept;
    ViewMode viewMode() const noexcept { return mode_; }

    void setViewportSize(ViewportSize size) noexcept;
    const viewport::Camera& camera() const noexcept { return camera_; }

    void onPointerDrag(const PointerInput& input) noexcept;
    void onWheel(double deltaSteps) noexcept;
    void focusOn(geom::Point3 target, units::Length span) noexcept;

    // Intersects the cursor ray with horizontal plane z = planeZ.
    // When maxTargetDistance is set (or in Orbit3D when omitted), hits farther
    // from camera_.target than the safe radius are rejected to prevent stray clicks.
    std::optional<geom::Point2> pickWorkPlane(
        double xPx,
        double yPx,
        units::Elevation planeZ,
        std::optional<units::Length> maxTargetDistance = std::nullopt) const noexcept;

private:
    void syncCameraPose() noexcept;

    ViewMode mode_ = ViewMode::Plan2D;
    ViewportSize size_{};
    double yawRad_   = 0.0;    // Azimuth around +Up (0 = looking north)
    double pitchRad_ = 1.15;   // Elevation angle above horizon in Orbit3D [rad]
    viewport::Camera camera_{};
};

} // namespace render
