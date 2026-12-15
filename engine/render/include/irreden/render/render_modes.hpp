#ifndef RENDER_MODES_H
#define RENDER_MODES_H

#include <irreden/ir_math.hpp>
#include <array>
#include <optional>
#include <string_view>

namespace IRRender {

enum class TrixelSampleLayout : int { RECTANGULAR = 0, LOCAL_TRIANGLES = 1, SOURCE_FACES = 2 };

/// Colour resolve of the camera-following RECTANGULAR gather
/// (`FrameDataTrixelToFramebuffer::gatherFilterDiagnostic_`). A measurement
/// switch, not a presentation setting: docs/design/continuous-camera-zoom.md
/// § "Filtered minification" records why production stays NEAREST. Depth,
/// alpha, entity id and hover always come from the nearest texel.
enum class GatherFilterDiagnostic : int {
    NEAREST = 0,
    /// Box-filtered colour over every texel the pixel footprint touches (the
    /// bleeding control).
    UNRESTRICTED = 1,
    /// The same box, restricted to texels that share the nearest texel's
    /// entity, face slot and flip within a planar depth step.
    OWNER = 2,
};

/// How the output canvas is scaled to fill the window.
enum class FitMode { FIT, STRETCH, UNKNOWN };

/// Controls how the voxel→trixel compute pass subdivides trixel cells.
/// - @c NONE          — no subdivision; voxels snap to the nearest trixel
///   grid cell. Fast, pixel-perfect. Equivalent to the old SNAPPED mode.
/// - @c POSITION_ONLY — positions are subdivided by @c subdivisions (no zoom
///   scaling), but SDF/shape evaluation stays at base resolution. Gives
///   smooth entity movement without the GPU cost of full zoom subdivision.
/// - @c FULL          — positions subdivided by @c subdivisions × zoom.
///   Smoothest camera panning but highest GPU cost. Equivalent to the old
///   SMOOTH mode. Changing mode or subdivisions mid-frame stalls the pipeline.
/// @note Currently global (per-frame). Per-entity subdivision modes are future work.
enum class SubdivisionMode { NONE = 0, POSITION_ONLY = 1, FULL = 2 };

namespace detail {

struct SubdivisionModeName {
    std::string_view name_;
    SubdivisionMode mode_;
    bool canonical_;
};

inline constexpr std::array kSubdivisionModeNames{
    SubdivisionModeName{"none", SubdivisionMode::NONE, true},
    SubdivisionModeName{"position_only", SubdivisionMode::POSITION_ONLY, true},
    SubdivisionModeName{"position", SubdivisionMode::POSITION_ONLY, false},
    SubdivisionModeName{"full", SubdivisionMode::FULL, true},
};

} // namespace detail

inline std::optional<SubdivisionMode> subdivisionModeFromString(std::string_view name) {
    for (const auto &entry : detail::kSubdivisionModeNames) {
        if (entry.name_ == name) {
            return entry.mode_;
        }
    }
    return std::nullopt;
}

inline const char *subdivisionModeName(SubdivisionMode mode) {
    for (const auto &entry : detail::kSubdivisionModeNames) {
        if (entry.mode_ == mode && entry.canonical_) {
            return entry.name_.data();
        }
    }
    return "unknown";
}

/// How FULL mode turns a display zoom into its whole-number density factor.
/// - @c NEAREST — the snapped-zoom rule: a zoom is a power of two, and a
///   directly written in-between value takes the nearer density.
/// - @c UP      — the continuous-zoom rule: the density never falls below the
///   zoom, so one backing texel never spans more than its own framebuffer
///   pixels and a nearest fetch only ever minifies.
enum class ZoomDensityRounding { NEAREST = 0, UP = 1 };

/// Raster density (backing texels per iso unit, per axis) of a canvas viewed
/// at @p zoom: the one whole-number consumer of the display zoom. Every other
/// reader of the zoom takes it exactly.
inline int voxelRenderEffectiveSubdivisions(
    SubdivisionMode mode, int baseSubdivisions, IRMath::vec2 zoom, ZoomDensityRounding rounding
) {
    switch (mode) {
    case SubdivisionMode::NONE:
        return 1;
    case SubdivisionMode::POSITION_ONLY:
        return IRMath::clamp(baseSubdivisions, 1, 16);
    case SubdivisionMode::FULL: {
        const float zoomMax = IRMath::max(zoom.x, zoom.y);
        const int zoomScale = rounding == ZoomDensityRounding::UP
                                  ? static_cast<int>(IRMath::ceil(zoomMax))
                                  : static_cast<int>(IRMath::round(zoomMax));
        return IRMath::clamp(baseSubdivisions * IRMath::max(1, zoomScale), 1, 16);
    }
    }
    return 1;
}

/// Where camera Z-yaw rotation pivots.
/// - @c ORIGIN        — yaw rotates content about the fixed world origin. A
///   panned-off-origin camera swings the scene in an arc. Deterministic and
///   selectable for demos that rely on it.
/// - @c CAMERA_CENTER — yaw rotates content about the world point under screen
///   center (the camera focus), so panning then rotating spins the scene in
///   place. The correction collapses to the default pivot's view offset at
///   `yaw == 0` — zero until a rotation gesture acquires at non-zero yaw — so
///   the cardinal fast path of a session that never does stays byte-identical
///   to @c ORIGIN. Engine default.
enum class RotationPivotMode { ORIGIN = 0, CAMERA_CENTER = 1 };

/// Yaw to hand `IRMath::cameraMoveRelativeToYaw` so a camera pan shifts
/// on-screen content by exactly the requested iso delta under a given pivot.
/// The helper inverts `d effectiveCameraIso / d cameraIso`, which departs from
/// the identity only for the screen-center default pivot, whose focus is
/// derived from the camera. An explicit focus is a fixed world point and
/// @c ORIGIN has no focus: both move the effective camera 1:1 with
/// `cameraIso`, so they take yaw 0 (the helper's identity).
constexpr float
cameraPanYawForPivot(RotationPivotMode mode, bool hasExplicitFocus, float visualYaw) {
    return mode == RotationPivotMode::CAMERA_CENTER && !hasExplicitFocus ? visualYaw : 0.0f;
}

} // namespace IRRender

#endif /* RENDER_MODES_H */
