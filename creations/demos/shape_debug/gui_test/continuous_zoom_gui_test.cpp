#include "gui_shot_assertions.hpp"
#include "gui_shot_tests.hpp"
#include "pointer_pick_fixtures.hpp"

#include <irreden/ir_math.hpp>
#include <irreden/ir_profile.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/ir_video.hpp>
#include <irreden/render/gui_test_assertions.hpp>

#include <cstddef>
#include <iterator>

namespace IRShapeDebug {
namespace {

// ---------------------------------------------------------------------------
// Fractional-zoom picking fixture (--continuous-zoom-gui-test)
// ---------------------------------------------------------------------------
// The hover-parity and drag-pan targets again, at a continuous zoom of 2.5.
// One trixel is then 5 x 2.5 game pixels, so every screen <-> iso conversion
// in the picking chain runs on a fractional vertical step: a step truncated to
// whole pixels moves the dragged content 2.5 / 2 as far as the cursor, and
// aims the off-centre hover a fifth of its distance from the screen centre
// short of the voxel.
//
// The three parity shots run with render subdivisions off, as in --gui-test,
// and frame their voxel at the screen centre; there the step cancels out and
// they prove only that the continuous placement draws what the hover reads.
// The drag-pan shot and the off-centre shot run under FULL, where 2.5 rasters
// at three backing texels per iso unit: they exercise the gather translation
// and the entity-id read at a fractional backing-texel pitch, and they are the
// two the step is load-bearing for.
constexpr float kContinuousGuiZoom = 2.5f;
// Iso cells between the screen centre and the voxel in the off-centre shot.
constexpr vec2 kContinuousGuiOffCentreIso = vec2(18.0f, 26.0f);

constexpr int kContinuousOffCentreShotIndex = kContinuousDragPanShotIndex + 1;

constexpr std::size_t kNumContinuousZoomGuiShots = kContinuousOffCentreShotIndex + 1;

IRVideo::AutoScreenshotShot
continuousPose(vec3 voxelWorld, const char *label, vec2 offCentreIso = vec2(0.0f)) {
    return {kContinuousGuiZoom, -IRMath::pos3DtoPos2DIso(voxelWorld) + offCentreIso, 0.0f, label};
}

std::span<const IRVideo::GuiTestShot, kNumContinuousZoomGuiShots>
continuousZoomShotTable(ShapeDebugState &state) {
    static const IRVideo::GuiTestShot shots[] = {
        {continuousPose(kHoverParityVoxelWorld, "continuous_zoom_hover_above_diagonal"),
         state.hoverParity_.shots_[0].events_,
         1},
        {continuousPose(kHoverParityVoxelWorld, "continuous_zoom_hover_below_diagonal"),
         state.hoverParity_.shots_[1].events_,
         1},
        {continuousPose(kHoverParityStackedVoxelWorld, "continuous_zoom_hover_row_above_occupied"),
         state.hoverParity_.shots_[2].events_,
         1},
        {continuousPose(kHoverParityVoxelWorld, "continuous_zoom_drag_pan_tracks_cursor"),
         state.dragPan_.events_,
         4},
        {continuousPose(
             kHoverParityVoxelWorld,
             "continuous_zoom_hover_off_centre",
             kContinuousGuiOffCentreIso
         ),
         state.continuousOffCentre_.events_,
         1},
    };
    return shots;
}

std::span<const ShotAssertions, kNumContinuousZoomGuiShots>
continuousZoomShotAssertions(ShapeDebugState &state) {
    static const ShotAssertions rows[] = {
        shotAssertions(state.hoverParity_.shots_[0].assertions_),
        shotAssertions(state.hoverParity_.shots_[1].assertions_),
        shotAssertions(state.hoverParity_.shots_[2].assertions_),
        shotAssertions(state.dragPan_.assertions_),
        shotAssertions(state.continuousOffCentre_.assertions_),
    };
    return rows;
}

} // namespace

std::span<const IRVideo::GuiTestShot> continuousZoomGuiShots(ShapeDebugState &state) {
    const auto shots = continuousZoomShotTable(state);
    IR_ASSERT(
        shots[kContinuousDragPanShotIndex].inputs_ == state.dragPan_.events_,
        "kContinuousDragPanShotIndex must name the drag-pan shot — its aim hook keys on it"
    );
    IR_ASSERT(
        shots[kContinuousOffCentreShotIndex].inputs_ == state.continuousOffCentre_.events_,
        "kContinuousOffCentreShotIndex must name the off-centre shot — its aim hook keys on it"
    );
    return shots;
}

void initContinuousZoomGuiFixture(ShapeDebugState &state) {
    state.continuousOffCentre_.assertions_[0] = IRPrefab::GuiTest::hoveredEntityId(
        state.hoverParity_.voxelEntity_,
        "hover_id_off_centre_is_voxel",
        kDragPanStableFrames
    );
}

void onContinuousZoomGuiAssertFrame(ShapeDebugState &state, int shotIndex, bool isCaptureFrame) {
    onHoverParityAssertFrame(state, shotIndex);
    onDragPanAssertFrame(state, shotIndex, kContinuousDragPanShotIndex);
    if (shotIndex == kContinuousOffCentreShotIndex) {
        // Re-aimed every live frame through the picking chain's own inverse:
        // the cursor lands on the voxel only if that inverse and the composite
        // agree on where a point this far from the centre is drawn.
        state.continuousOffCentre_.events_[0].screenPx_ = IRRender::worldPos3DToMouseScreenPx(
            kHoverParityVoxelWorld + vec3(0.0f, 0.0f, kHoverParityBelowDiagonalZ)
        );
    }
    const ShotAssertions &shot = continuousZoomShotAssertions(state)[shotIndex];
    IRPrefab::GuiTest::onFrame(
        state.continuousZoomLatch_,
        shotIndex,
        isCaptureFrame,
        continuousZoomShotTable(state)[shotIndex].render_.label_,
        shot.assertions_,
        shot.count_
    );
}

} // namespace IRShapeDebug
