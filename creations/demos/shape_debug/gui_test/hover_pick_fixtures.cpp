#include "pointer_pick_fixtures.hpp"

#include <irreden/ir_entity.hpp>
#include <irreden/ir_input.hpp>
#include <irreden/ir_profile.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/entity/components/component_local_transform.hpp>
#include <irreden/input/systems/system_entity_hover_detect.hpp>
#include <irreden/render/components/component_gui_position.hpp>
#include <irreden/render/components/component_trixel_canvas_render_behavior.hpp>
#include <irreden/render/components/component_trixel_framebuffer.hpp>
#include <irreden/render/components/component_widget.hpp>
#include <irreden/render/gui_test_assertions.hpp>
#include <irreden/render/settings_menu.hpp>
#include <irreden/render/text.hpp>
#include <irreden/render/widgets.hpp>
#include <irreden/voxel/components/component_shape_descriptor.hpp>
#include <irreden/voxel/components/component_voxel_set.hpp>

#include <string>
#include <vector>

namespace IRShapeDebug {
namespace {

constexpr vec3 kEventCursorTargetWorld = kHoverParityVoxelWorld + vec3(4.0f, 0.0f, 0.0f);
constexpr vec3 kEventCursorOccluderWorld = kEventCursorTargetWorld + vec3(0.5f, 0.5f, -0.25f);
constexpr vec3 kCoveredVoxelAim = kCoveredVoxelWorld + vec3(0.0f, 0.0f, -0.375f);

// ---------------------------------------------------------------------------
// Drag-pan tracking fixture (--gui-test)
// ---------------------------------------------------------------------------
// A middle-drag pan is a grab: the content under the cursor at the press stays
// under it for the whole drag. The cursor delta arrives in window points and
// the pan divides it by a step size in viewport pixels, so on a display whose
// framebuffer is denser than its window the two only agree through the
// point-to-pixel conversion — without it the content travels a fraction of the
// cursor's distance and slides out from under it.
//
// The shot hovers the isolated hover-parity voxel, presses, drags further than
// the voxel is wide on screen at any content scale the fixture runs at, and
// releases; the GPU hover readback must still name the voxel at the cursor's
// new position. The voxel sits alone in an empty region, so a pan that falls
// short reads no entity at all.
constexpr IRMath::ivec2 kDragPanCursorDelta{160, 96};

IRMath::ivec2 widgetCenterScreenPx(EntityId widget) {
    const ivec2 pos = IREntity::getComponent<C_GuiPosition>(widget).pos_;
    const ivec2 size = IREntity::getComponent<C_Widget>(widget).size_;
    return IRRender::guiTrixelToScreenPx(vec2(pos) + vec2(size) * 0.5f);
}

bool eventCursorPickPredicate(const void *context, std::string &actual) {
    const auto &state = *static_cast<const ShapeDebugState *>(context);
    const auto expected = state.presentedPick_.activeShot_ == kEventCursorFrontSdfShotIndex
                              ? state.presentedPick_.frontSdf_
                              : state.presentedPick_.target_;
    actual = fmt::format(
        "clicked={} hover-at-click={} expected={} frame={} stale={} source-verified={}",
        state.presentedPick_.clicked_,
        state.presentedPick_.hoveredAtClick_,
        expected,
        state.presentedPick_.clickFrame_,
        state.presentedPick_.staleAtClick_,
        state.presentedPick_.sourceVerified_
    );
    if (state.presentedPick_.activeShot_ == kEventCursorFrontSdfShotIndex) {
        actual += fmt::format(
            " verified-pixel=({}, {}) click-pixel=({}, {})",
            state.presentedPick_.verifiedPixel_.x,
            state.presentedPick_.verifiedPixel_.y,
            state.presentedPick_.clickedPixel_.x,
            state.presentedPick_.clickedPixel_.y
        );
        if (state.presentedPick_.clickedPixel_ != state.presentedPick_.verifiedPixel_)
            return false;
    }
    return state.presentedPick_.sourceVerified_ && state.presentedPick_.clicked_ == expected &&
           state.presentedPick_.hoveredAtClick_ == expected &&
           state.presentedPick_.clickFrame_ != 0 && !state.presentedPick_.staleAtClick_;
}

bool eventCursorStaleTicksPredicate(const void *context, std::string &actual) {
    const auto &state = *static_cast<const ShapeDebugState *>(context);
    const auto count = IRRender::getRenderManager().staleMouseTrixelPickInputTicks() -
                       state.presentedPick_.staleTicksAtStart_;
    actual = fmt::format("stale-input-ticks={}", count);
    return count == 0;
}

// Select a different event pixel whose presented depth was overwritten by the highlight
// and whose retained scatter owner is the voxel behind the SDF.
bool aimHighlightedOcclusionClick(ShapeDebugState &state) {
    const auto &framebuffer = IREntity::getComponent<C_TrixelCanvasFramebuffer>("mainFramebuffer");
    const ivec2 size = framebuffer.getResolutionPlusBuffer();
    const ivec2 origin = IRRender::mouseMainFramebufferPixel();
    state.presentedPick_.verifiedPixel_ = ivec2(-1);
    const ivec2 radius(static_cast<int>(2 * kHoverParityZoom));
    const ivec2 lo = IRMath::max(origin - radius, ivec2(0));
    const ivec2 hi = IRMath::min(origin + radius + ivec2(1), size);
    const ivec2 extent = hi - lo;
    if (extent.x <= 0 || extent.y <= 0)
        return false;
    const int firstRow = IRRender::compositeDepthTextureRow(hi.y - 1, size.y);
    std::vector<float> depths(extent.x * extent.y);
    std::vector<uvec2> owners(depths.size());
    IRRender::device()->finish();
    framebuffer.getTextureDepth().getSubImage2D(
        lo.x,
        firstRow,
        extent.x,
        extent.y,
        IRRender::PixelDataFormat::DEPTH_COMPONENT,
        IRRender::PixelDataType::FLOAT32,
        depths.data()
    );
    framebuffer.framebuffer_.second->getTextureEntityIds().getSubImage2D(
        lo.x,
        firstRow,
        extent.x,
        extent.y,
        IRRender::PixelDataFormat::RG_INTEGER,
        IRRender::PixelDataType::UINT32,
        owners.data()
    );
    int highlighted = 0;
    IREntity::EntityId firstHighlightedOwner = IREntity::kNullEntity;
    int covered = 0;
    int overlapping = 0;
    int nearestDistance = extent.x * extent.x + extent.y * extent.y;
    ivec2 clickAim{};
    for (int y = lo.y; y < hi.y; ++y) {
        const int row = IRRender::compositeDepthTextureRow(y, size.y) - firstRow;
        for (int x = lo.x; x < hi.x; ++x) {
            const int index = row * extent.x + (x - lo.x);
            const auto owner = IRRender::decodeCarrierEntityId(owners[index]);
            const bool voxel = owner == state.presentedPick_.coveredVoxel_;
            if (depths[index] == 0.0f) {
                if (highlighted == 0)
                    firstHighlightedOwner = owner;
                ++highlighted;
            }
            covered += voxel;
            const ivec2 pixel(x, y);
            if (depths[index] != 0.0f || !voxel)
                continue;
            ++overlapping;
            const ivec2 delta = pixel - origin;
            const int distance = delta.x * delta.x + delta.y * delta.y;
            if (distance == 0 || distance >= nearestDistance)
                continue;
            const vec2 lower = IRRender::mainFramebufferPixelToWindowPoints(vec2(pixel));
            const vec2 upper = IRRender::mainFramebufferPixelToWindowPoints(vec2(pixel + ivec2(1)));
            const ivec2 aim(IRMath::ceil(lower));
            if (float(aim.x) >= upper.x || float(aim.y) >= upper.y)
                continue;
            nearestDistance = distance;
            state.presentedPick_.verifiedPixel_ = pixel;
            clickAim = aim;
        }
    }
    IR_LOG_INFO(
        "PICK-OCCLUSION origin=({}, {}) highlighted={} covered={} overlap={} target=({}, {}) "
        "owner={} first-highlighted-owner={}",
        origin.x,
        origin.y,
        highlighted,
        covered,
        overlapping,
        state.presentedPick_.verifiedPixel_.x,
        state.presentedPick_.verifiedPixel_.y,
        state.presentedPick_.coveredVoxel_,
        firstHighlightedOwner
    );
    if (state.presentedPick_.verifiedPixel_.x < 0)
        return false;
    for (int i = 1; i < 4; ++i)
        state.presentedPick_.staleEvents_[i].screenPx_ = clickAim;
    return true;
}

void aimHoverParity(HoverParityShot &shot) {
    const IRMath::ivec2 px = IRRender::worldPos3DToMouseScreenPx(
        shot.voxelWorld_ + vec3(0.0f, 0.0f, shot.worldZOffset_)
    );
    for (IRVideo::GuiInputEvent &event : shot.events_) {
        event.screenPx_ = px;
    }
}

} // namespace

void ClickTriple::aimAt(IRMath::ivec2 screenPx) {
    for (IRVideo::GuiInputEvent &event : events_) {
        event.screenPx_ = screenPx;
    }
}

IREntity::EntityId createCornerVoxel(vec3 world, Color color) {
    return IREntity::createEntity(
        C_LocalTransform{world},
        C_VoxelSetNew{ivec3(1), color, IRComponents::EntityAnchor::CORNER}
    );
}

// Native widget text fixture. Its widgets exist for the whole run but are
// shown, and the theme names the built-in font, only during the native shots,
// so every other shot draws exactly what it drew before. The open strip of
// `dropdown_` lies over `coveredLabels_`; `hiddenLabel_` is hidden for the
// hidden-widget shot alone.
void initNativeWidgetFixture(ShapeDebugState &state) {
    IRPrefab::Text::builtinFont();
    auto &fixture = state.nativeWidgets_;
    fixture.dropdown_ = IRPrefab::Widget::makeDropdown(
        ivec2(24, 40),
        ivec2(120, 20),
        std::vector<std::string>{"ALPHA", "BETA", "GAMMA"},
        0,
        18
    );
    fixture.coveredLabels_[0] =
        IRPrefab::Widget::makeLabel(ivec2(28, 64), "COVERED ONE", kNativeCoveredLabelColor);
    fixture.coveredLabels_[1] =
        IRPrefab::Widget::makeLabel(ivec2(28, 82), "COVERED TWO", kNativeCoveredLabelColor);
    fixture.hiddenLabel_ = IRPrefab::Widget::makeLabel(ivec2(180, 40), kNativeHiddenLabelText);
    fixture.textInput_ = IRPrefab::Widget::makeTextInput(ivec2(180, 70), ivec2(160, 22), "", 16);
    for (const EntityId widget :
         {fixture.dropdown_,
          fixture.coveredLabels_[0],
          fixture.coveredLabels_[1],
          fixture.hiddenLabel_,
          fixture.textInput_}) {
        IRPrefab::Widget::setVisible(widget, false);
    }
}

void setNativeWidgetFixtureActive(ShapeDebugState &state, bool active) {
    auto &fixture = state.nativeWidgets_;
    if (fixture.active_ == active) {
        return;
    }
    fixture.active_ = active;
    auto &theme = IRPrefab::Widget::defaultTheme();
    theme.font_ = active ? IRPrefab::Text::builtinFont() : IRRender::kInvalidFontId;
    theme.sizePx_ = kNativeWidgetSizePx;
    for (const EntityId widget :
         {fixture.dropdown_,
          fixture.coveredLabels_[0],
          fixture.coveredLabels_[1],
          fixture.hiddenLabel_,
          fixture.textInput_}) {
        IRPrefab::Widget::setVisible(widget, active);
    }
}

void aimNativeWidgetFixture(ShapeDebugState &state) {
    auto &fixture = state.nativeWidgets_;
    const IRMath::ivec2 header = widgetCenterScreenPx(fixture.dropdown_);
    fixture.openClick_.aimAt(header);
    fixture.closeClick_.aimAt(header);
    const IRMath::ivec2 input = widgetCenterScreenPx(fixture.textInput_);
    for (int i = 0; i < 3; ++i) {
        fixture.typeEvents_[i].screenPx_ = input;
    }
}

// One left-click, aimed at a screen pixel that is not known until run time: the
// menu centers itself on the GUI canvas and a dropdown's item strip only exists
// while expanded, so `fillClickTargets()` fills every target from the live panel
// each frame (the runtime-filled-events pattern voxel_editor's probe-map shots
// use). The MOVE establishes hover; PRESS/RELEASE carry the same position so the
// widget state machine sees a click that begins and ends inside one hitbox.
// The CHECKERBOARD shot's capture is visible-effect evidence: the tint reaches
// the scene behind the open menu, so the frame pairs against settings_menu_open
// at identical framing.
// An ENUM row takes two clicks — one on the header to expand, one on the item.

// Cursor-to-pixel oracle. A click that lands is a round trip — GUI trixel →
// cursor → GUI trixel — and a forward and inverse mapping that are wrong by the
// same factor pass it. This pair ties the cursor to drawn pixels instead: the
// PAUSE checkbox box repaints in its hover colour only while the cursor's GUI
// trixel is inside the row, and the assertion reads the screen target at the
// cursor's own pixel, so it passes only when the row is drawn where the cursor
// is. `_idle` parks the cursor in the canvas corner and samples the box at the
// pixel the next shot's cursor will occupy; `_row` moves there and requires
// that pixel to have changed.
void fillClickTargets(ShapeDebugState &state) {
    const IRMath::ivec2 pausePx = IRPrefab::SettingsMenu::rowWidgetScreenPx(kPauseSettingIndex);
    if (pausePx == IRMath::ivec2(0)) {
        return; // menu not open yet this frame; the next one fills it
    }
    // The center of the checkbox's box, not of the row: the box is the only
    // part of an unchecked checkbox row whose fill follows the hover state.
    const EntityId pauseWidget = IRPrefab::SettingsMenu::rowWidget(kPauseSettingIndex);
    const IRMath::ivec2 pausePos = IREntity::getComponent<C_GuiPosition>(pauseWidget).pos_;
    const IRMath::ivec2 pauseSize = IREntity::getComponent<C_Widget>(pauseWidget).size_;
    const float boxHalf =
        static_cast<float>(IRPrefab::Widget::defaultTheme().checkboxBoxSize_) * 0.5f;
    state.hoverPixel_.hoverEvents_[0].screenPx_ = IRRender::guiTrixelToScreenPx(vec2(
        static_cast<float>(pausePos.x) + boxHalf,
        static_cast<float>(pausePos.y) + static_cast<float>(pauseSize.y) * 0.5f
    ));
    state.pauseOnClick_.aimAt(pausePx);
    state.pauseOffClick_.aimAt(pausePx);
    state.checkerboardOnClick_.aimAt(
        IRPrefab::SettingsMenu::rowWidgetScreenPx(kCheckerboardSettingIndex)
    );
    state.luaSettingOnClick_.aimAt(IRPrefab::SettingsMenu::rowWidgetScreenPx(kLuaSettingIndex));
    state.pivotExpandClick_.aimAt(
        IRPrefab::SettingsMenu::rowWidgetScreenPx(kRotationPivotSettingIndex)
    );
    state.overlayExpandClick_.aimAt(
        IRPrefab::SettingsMenu::rowWidgetScreenPx(kDebugOverlaySettingIndex)
    );
    state.quitClick_.aimAt(IRPrefab::SettingsMenu::quitButtonScreenPx());

    // Item rows exist only between the two clicks, so these resolve during the
    // expand shot rather than at first open. `enumItemScreenPx` reads ivec2(0)
    // while collapsed — keep the last good aim instead of zeroing the target,
    // which would send the following shot's click to the screen corner.
    const IRMath::ivec2 pivotItemPx =
        IRPrefab::SettingsMenu::enumItemScreenPx(kRotationPivotSettingIndex, kPivotOrigin);
    if (pivotItemPx != IRMath::ivec2(0)) {
        state.pivotItemClick_.aimAt(pivotItemPx);
    }
    const IRMath::ivec2 overlayItemPx =
        IRPrefab::SettingsMenu::enumItemScreenPx(kDebugOverlaySettingIndex, kOverlayAo);
    if (overlayItemPx != IRMath::ivec2(0)) {
        state.overlayItemClick_.aimAt(overlayItemPx);
    }
}

void bindEventCursorPickProbe(ShapeDebugState &state, IRScript::LuaScript &lua) {
    lua.lua().set_function("eventCursorHovered", [&state](IREntity::EntityId entity) {
        state.presentedPick_.hovered_ = entity;
    });
    lua.lua().set_function("eventCursorClicked", [&state](IREntity::EntityId entity, int button) {
        if (button != static_cast<int>(IRComponents::EntityClickButton::LEFT))
            return;
        state.presentedPick_.clicked_ = entity;
        state.presentedPick_.clickedPixel_ = IRRender::mouseMainFramebufferPixel();
        state.presentedPick_.hoveredAtClick_ = state.presentedPick_.hovered_;
        const auto pick = IRRender::getMouseTrixelPick();
        state.presentedPick_.clickFrame_ = pick.frameId_;
        state.presentedPick_.staleAtClick_ = pick.stale_;
    });
    auto &handlers = IRSystem::getEntityEventHandlers();
    handlers.addOnHovered(lua.lua()["eventCursorHovered"]);
    handlers.addOnClicked(lua.lua()["eventCursorClicked"]);
}

// Aimed once, on the shot's first live frame: the drag moves the camera, so a
// re-aim on a later frame would chase the voxel instead of holding the cursor
// path fixed.
void onDragPanAssertFrame(ShapeDebugState &state, int shotIndex, int dragPanShotIndex) {
    if (shotIndex != dragPanShotIndex || state.dragPan_.aimed_) {
        return;
    }
    state.dragPan_.aimed_ = true;
    const IRMath::ivec2 start = IRRender::worldPos3DToMouseScreenPx(
        kHoverParityVoxelWorld + vec3(0.0f, 0.0f, kHoverParityBelowDiagonalZ)
    );
    state.dragPan_.events_[0].screenPx_ = start;
    state.dragPan_.events_[1].screenPx_ = start;
    state.dragPan_.events_[2].screenPx_ = start + kDragPanCursorDelta;
    state.dragPan_.events_[3].screenPx_ = start + kDragPanCursorDelta;
}

// ---------------------------------------------------------------------------
// GPU hover entity-id parity fixture (--gui-test)
// ---------------------------------------------------------------------------
// Hover identity follows display identity: the trixel→framebuffer gather
// hover-gates on the cursor's RAW canvas texel (`floor(displayOrigin)` vs the
// CPU `mouseCanvasTexelWorld()`) and reads the entity id at that same texel,
// so every hovered fragment reports the id of what it displays. The triangle
// lattice (`trixelFramebufferSamplePosition`, `mouseTrixelPositionWorld()`)
// is not in the hover path at all — its cell straddles two raw texel rows, so
// a hover compare in that space selects fragments displaying two different
// texels. Nothing else in the harness can see either defect: `picksVoxel` is a
// CPU ray cast, and the widget assertions route hover over targets many
// trixels wide.
//
// Single voxels alone in an empty region of the fixture scene, each framed by
// itself with render subdivisions off so a canvas texel is a 2·zoom × zoom
// game-px rectangle and a quarter-texel aim clears the cell diagonal by several
// pixels (the diagonal is where a lattice-space compare would start selecting
// the row above). The cursor rests in the voxel's top-right (Z-face) texel:
//   `_above_diagonal` — texel fract (0.5, 0.25), row above empty canvas. A
//     lattice-shifted id read reports nothing; the raw read reports the voxel.
//   `_below_diagonal` — texel fract (0.5, 0.75), same voxel: the lattice
//     shift would not fire here, so every contract reports the voxel. The
//     control that proves the aim lands on the voxel.
//   `_row_above_occupied` — the `_above_diagonal` aim on a second voxel whose
//     row above holds a nearer neighbour voxel, evaluated on each of the last
//     three live frames. Under the raw compare every frame names the voxel;
//     a lattice-space compare with a raw read flips between the voxel and
//     its neighbour from frame to frame (two writers, two texels, one
//     non-atomic SSBO slot), and a lattice-space read names the neighbour
//     every frame.
//
// `kHoverParityStackedVoxelWorld` is 16 canvas rows below the isolated voxel
// (same column): far enough that neither site is within a row of the other's
// cursor texel. `kHoverParityNeighbourOffset` is one canvas row up
// (`iso.y = -x - y + 2z` → -1, `iso.x = x - y` unchanged) and one iso-depth unit
// nearer, so it is the texel a lattice shift lands on and it wins a depth
// arbitration against the voxel under the cursor.
//
// `worldPos3DToMouseScreenPx` aims at canvas iso `iso(P) + 0.5`, and the
// gather samples that at the centre of raw texel `base + (1, 1)` — the CPU
// iso frame sits one texel up-left of the raw canvas index, the `+ (1, 1)`
// in `mouseCanvasTexelWorld()`. Rows are `iso.y = -x - y + 2z`, so a
// world-z offset dz moves the aim 2·dz rows while the column stays at
// `base.x + 1`, fract 0.5: -0.625 lands on row 0 at fract 0.25, -0.375 on
// row 0 at fract 0.75.
//
// The stacked shot must agree on `kHoverParityStableFrames` trailing live
// frames: --continuous-zoom-gui-test settles three frames after the MOVE before
// its capture frame and the readback lags the draw by one, so three is every
// settled readback that run has.
void initHoverParityFixture(ShapeDebugState &state) {
    state.hoverParity_.voxelEntity_ = createCornerVoxel(kHoverParityVoxelWorld, kHoverParityColor);
    state.hoverParity_.stackedVoxelEntity_ =
        createCornerVoxel(kHoverParityStackedVoxelWorld, kHoverParityColor);
    state.hoverParity_.neighbourEntity_ = createCornerVoxel(
        kHoverParityStackedVoxelWorld + kHoverParityNeighbourOffset,
        kHoverParityNeighbourColor
    );
    if (state.scene_ == Scene::GUI_TEST) {
        // The empty background can draw before scatter. Its own hover highlight would
        // write zero depth and reject the voxel before the SDF gather gets to cover it.
        C_TrixelCanvasRenderBehavior backgroundBehavior{};
        backgroundBehavior.mouseHoverEnabled_ = false;
        IREntity::setComponent(IRRender::getCanvas("background"), backgroundBehavior);

        state.presentedPick_.target_ =
            createCornerVoxel(kEventCursorTargetWorld, kHoverParityNeighbourColor);
        IREntity::createEntity(
            C_LocalTransform{kEventCursorOccluderWorld},
            C_ShapeDescriptor{IRRender::ShapeType::BOX, vec4(1.0f), Color{220, 110, 80, 255}}
        );
        // The yawed scatter must back the whole highlighted gather texel, including its corners.
        state.presentedPick_.coveredVoxel_ = IREntity::createEntity(
            C_LocalTransform{kCoveredVoxelWorld},
            C_VoxelSetNew{ivec3(5, 5, 1), kHoverParityColor, IRComponents::EntityAnchor::CENTER}
        );
        const vec3 towardsCamera = IRMath::isoPixelToPos3DYawed(vec2(0), -6.0f, kEventCursorYaw);
        state.presentedPick_.frontSdf_ = IREntity::createEntity(
            C_LocalTransform{kCoveredVoxelAim + towardsCamera},
            C_ShapeDescriptor{IRRender::ShapeType::BOX, vec4(3.0f), Color{220, 110, 80, 255}}
        );
    }
    state.hoverParity_.shots_[0].assertions_[0] = IRPrefab::GuiTest::hoveredEntityId(
        state.hoverParity_.voxelEntity_,
        "hover_id_above_diagonal_is_raw_texel"
    );
    state.hoverParity_.shots_[1].assertions_[0] = IRPrefab::GuiTest::hoveredEntityId(
        state.hoverParity_.voxelEntity_,
        "hover_id_below_diagonal_is_voxel"
    );
    state.hoverParity_.shots_[2].assertions_[0] = IRPrefab::GuiTest::hoveredEntityId(
        state.hoverParity_.stackedVoxelEntity_,
        "hover_id_row_above_occupied_is_stable",
        kHoverParityStableFrames
    );
    state.hoverParity_.subdivided_.assertions_[0] = IRPrefab::GuiTest::hoveredEntityId(
        state.hoverParity_.voxelEntity_,
        "hover_id_full_base_two_is_voxel",
        kHoverParityStableFrames
    );
    state.dragPan_.assertions_[0] = IRPrefab::GuiTest::hoveredEntityId(
        state.hoverParity_.voxelEntity_,
        "hover_id_follows_drag_pan",
        kDragPanStableFrames
    );
    state.presentedPick_.currentAssertions_[0] =
        IRPrefab::GuiTest::pickFrameCurrent(30, "newest_completed_pick_frame");
    state.presentedPick_.currentAssertions_[1] =
        IRPrefab::GuiTest::pickStaleClear(30, "settled_cursor_is_current");
    state.presentedPick_.staleAssertions_[0] =
        IRPrefab::GuiTest::pickStaleClear(3, "same_batch_move_press_is_current");
    state.presentedPick_.staleAssertions_[1] = IRPrefab::GuiTest::predicate(
        &eventCursorPickPredicate,
        &state,
        "same_batch_click_and_hover_target_b"
    );
    state.presentedPick_.staleAssertions_[2] = IRPrefab::GuiTest::predicate(
        &eventCursorStaleTicksPredicate,
        &state,
        "event_cursor_stale_input_ticks"
    );
    state.presentedPick_.delayedPressAssertions_[0] =
        IRPrefab::GuiTest::pickStaleClear(3, "delayed_press_pick_is_current");
    state.presentedPick_.delayedPressAssertions_[1] = IRPrefab::GuiTest::predicate(
        &eventCursorPickPredicate,
        &state,
        "delayed_press_click_and_hover_target_b"
    );
    state.presentedPick_.delayedPressAssertions_[2] = IRPrefab::GuiTest::predicate(
        &eventCursorStaleTicksPredicate,
        &state,
        "delayed_press_stale_input_ticks"
    );
    state.presentedPick_.destroyedAssertions_[0] =
        IRPrefab::GuiTest::pickEntityEmpty("destroyed_entity_is_filtered");
    IR_LOG_INFO(
        "--- hover-parity fixture: entity {} at ({},{},{}); stacked entity {} at ({},{},{}), "
        "neighbour {} one row above ---",
        state.hoverParity_.voxelEntity_,
        kHoverParityVoxelWorld.x,
        kHoverParityVoxelWorld.y,
        kHoverParityVoxelWorld.z,
        state.hoverParity_.stackedVoxelEntity_,
        kHoverParityStackedVoxelWorld.x,
        kHoverParityStackedVoxelWorld.y,
        kHoverParityStackedVoxelWorld.z,
        state.hoverParity_.neighbourEntity_
    );
}

// The parity shots need a magnified texel to resolve its diagonal. The FULL
// shot uses zoom 8 so doubling the base reaches density 16 without clipping.
void onHoverParityAssertFrame(ShapeDebugState &state, int shotIndex, bool includeSubdivided) {
    auto &hover = state.hoverParity_;
    const bool subdivided = includeSubdivided && shotIndex == kSubdividedHoverShotIndex;
    if (shotIndex != hover.lastShot_) {
        hover.lastShot_ = shotIndex;
        if (shotIndex == 0) {
            hover.restoreSubdivisionMode_ = IRRender::getSubdivisionMode();
            IRRender::setSubdivisionMode(IRRender::SubdivisionMode::NONE);
        } else if (subdivided) {
            hover.restoreBase_ = IRRender::getVoxelRenderSubdivisions();
            hover.restoreHighlight_ = IRRender::isHoveredTrixelVisible();
            IRRender::setSubdivisionMode(IRRender::SubdivisionMode::FULL);
            IRRender::setVoxelRenderSubdivisions(2);
            IRRender::setHoveredTrixelVisible(true);
        } else if (
            shotIndex == (includeSubdivided ? kPresentedPickCurrentShotIndex : kNumHoverParityShots)
        ) {
            IRRender::setSubdivisionMode(hover.restoreSubdivisionMode_);
            if (includeSubdivided) {
                IRRender::setVoxelRenderSubdivisions(hover.restoreBase_);
                IRRender::setHoveredTrixelVisible(hover.restoreHighlight_);
            }
        }
    }
    if (subdivided) {
        aimHoverParity(hover.subdivided_);
    } else if (shotIndex < kNumHoverParityShots) {
        aimHoverParity(hover.shots_[shotIndex]);
    }
}

void onPresentedPickAssertFrame(ShapeDebugState &state, int shotIndex) {
    const ivec2 target = IRRender::worldPos3DToMouseScreenPx(
        kHoverParityVoxelWorld + vec3(0.0f, 0.0f, kHoverParityBelowDiagonalZ)
    );
    if ((shotIndex >= kPresentedPickStaleShotIndex &&
         shotIndex <= kEventCursorDelayedPressShotIndex) &&
        shotIndex != state.presentedPick_.activeShot_) {
        if (state.presentedPick_.activeShot_ == kEventCursorFrontSdfShotIndex) {
            IRRender::setHoveredTrixelVisible(state.presentedPick_.restoreHighlight_);
            IRRender::setSubdivisionMode(state.presentedPick_.restoreSubdivision_);
        }
        if (shotIndex == kEventCursorFrontSdfShotIndex) {
            state.presentedPick_.restoreHighlight_ = IRRender::isHoveredTrixelVisible();
            state.presentedPick_.restoreSubdivision_ = IRRender::getSubdivisionMode();
            IRRender::setHoveredTrixelVisible(true);
            IRRender::setSubdivisionMode(IRRender::SubdivisionMode::NONE);
        }
        state.presentedPick_.activeShot_ = shotIndex;
        state.presentedPick_.shotFrame_ = 0;
        state.presentedPick_.sourceVerified_ = shotIndex != kEventCursorFrontSdfShotIndex &&
                                               shotIndex != kEventCursorBackgroundShotIndex;
        state.presentedPick_.clicked_ = IREntity::kNullEntity;
        state.presentedPick_.hoveredAtClick_ = IREntity::kNullEntity;
        state.presentedPick_.clickFrame_ = 0;
        state.presentedPick_.staleTicksAtStart_ =
            IRRender::getRenderManager().staleMouseTrixelPickInputTicks();
        vec3 start = kHoverParityVoxelWorld + vec3(0.0f, 0.0f, -0.5f);
        if (shotIndex == kEventCursorFrontSdfShotIndex)
            start = kCoveredVoxelAim;
        if (shotIndex == kEventCursorBackgroundShotIndex)
            start = kHoverParityVoxelWorld + vec3(0.0f, 5.0f, 0.0f);
        const ivec2 first = IRRender::worldPos3DToMouseScreenPx(start);
        const ivec2 second = shotIndex == kEventCursorFrontSdfShotIndex
                                 ? first
                                 : IRRender::worldPos3DToMouseScreenPx(kEventCursorOccluderWorld);
        state.presentedPick_.staleEvents_[0].screenPx_ = first;
        for (int i = 1; i < 4; ++i) {
            state.presentedPick_.staleEvents_[i].screenPx_ = second;
        }
        state.presentedPick_.delayedPressEvents_[0].screenPx_ = first;
        for (int i = 1; i < 4; ++i) {
            state.presentedPick_.delayedPressEvents_[i].screenPx_ = second;
        }
    }
    if (shotIndex == state.presentedPick_.activeShot_ &&
        state.presentedPick_.shotFrame_++ == state.presentedPick_.staleEvents_[1].frameOffset_) {
        if (shotIndex == kEventCursorBackgroundShotIndex) {
            const auto old = IRRender::getMouseTrixelPick();
            state.presentedPick_.sourceVerified_ =
                old.frameId_ != 0 && !old.stale_ && old.entity_ == IREntity::kNullEntity &&
                IRMath::roundVec(IRInput::getMousePosition()) ==
                    state.presentedPick_.staleEvents_[0].screenPx_;
        } else if (shotIndex == kEventCursorFrontSdfShotIndex) {
            state.presentedPick_.sourceVerified_ = aimHighlightedOcclusionClick(state);
        }
    }
    if (shotIndex == kPresentedPickDestroyedShotIndex && !state.presentedPick_.destroyAimed_) {
        state.presentedPick_.destroyAimed_ = true;
        state.presentedPick_.destroyedEvents_[0].screenPx_ = target;
    }
    if (shotIndex == kPresentedPickDestroyedShotIndex && !state.presentedPick_.destroyIssued_ &&
        IRRender::getMouseTrixelPick().entity_ == state.hoverParity_.voxelEntity_) {
        state.presentedPick_.destroyArmed_ = true;
    }
}

void destroyPresentedPickFixtureOnUpdate(ShapeDebugState &state) {
    if (!state.presentedPick_.destroyArmed_ || state.presentedPick_.destroyIssued_) {
        return;
    }
    IREntity::destroyEntity(state.hoverParity_.voxelEntity_);
    state.presentedPick_.destroyIssued_ = true;
}

} // namespace IRShapeDebug
