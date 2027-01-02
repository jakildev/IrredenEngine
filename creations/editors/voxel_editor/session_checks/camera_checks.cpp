#include "session_checks.hpp"
#include "../document/document.hpp"
#include "../tools/tools.hpp"

#include "../editor_operations.hpp"

#include <irreden/ir_window.hpp>
#include <irreden/render/cursor_pivot.hpp>

using namespace IRComponents;
using namespace IRMath;

namespace IRVoxelEditor {

ivec3 screenAlignmentSourceCell(const EditorState &editor) {
    const auto &set = IREntity::getComponent<C_VoxelSetNew>(editor.editableVoxelSet_);
    return ivec3(set.size_.x / 2, set.size_.y / 2, set.size_.z - 1);
}

void prepareScreenAlignment(EditorState &editor, int shotIndex) {
    const auto phase = screenAlignmentPhase(shotIndex);
    if (editor.alignmentShot_ != shotIndex) {
        editor.alignmentShot_ = shotIndex;
        editor.alignmentSamplesSeen_ = 0;
        editor.alignmentSamplesMatch_ = true;
        auto &set = IREntity::getComponent<C_VoxelSetNew>(editor.editableVoxelSet_);
        if (phase != ScreenAlignmentPhase::COMMIT && phase != ScreenAlignmentPhase::FLOOR_COMMIT) {
            set.deactivateAll();
            if (phase != ScreenAlignmentPhase::GHOST_ONLY &&
                phase != ScreenAlignmentPhase::FLOOR_HOVER) {
                const auto flat =
                    IRMath::index3DtoIndex1D(screenAlignmentSourceCell(editor), set.size_);
                set.mutableAuthoredRecords()[flat].color_ = Color{224, 64, 32, 255};
                set.resyncAfterAuthoredEdits();
            }
        }
        editor.sculpt_.tool_ = SculptTool::BRUSH;
        editor.activeSwatchIdx_ = 4;
        editor.sculpt_.showGrid_ = phase == ScreenAlignmentPhase::GRID_ON;
        hideSculptGhost(editor);
        IRRender::setDebugOverlay(
            phase == ScreenAlignmentPhase::NORMALS ? IRRender::DebugOverlayMode::NORMALS
                                                   : IRRender::DebugOverlayMode::UNLIT
        );
    }
    auto &events = editor.session_.segments_[shotIndex].events_;
    const bool floor =
        phase == ScreenAlignmentPhase::FLOOR_HOVER || phase == ScreenAlignmentPhase::FLOOR_COMMIT;
    const bool interactive =
        floor || phase == ScreenAlignmentPhase::HOVER || phase == ScreenAlignmentPhase::COMMIT;
    const auto cursor =
        floor
            ? editor.alignmentProbe_.floorCursorWindowPoints(shotIndex / kScreenAlignmentPhaseCount)
            : editor.alignmentProbe_.cursorWindowPoints(shotIndex / kScreenAlignmentPhaseCount);
    events[0].screenPx_ = interactive && cursor ? *cursor : ivec2(0);
    if (phase == ScreenAlignmentPhase::HOVER) {
        const auto samples =
            editor.alignmentProbe_.hoverCursorWindowPoints(shotIndex / kScreenAlignmentPhaseCount);
        const auto &set = IREntity::getComponent<C_VoxelSetNew>(editor.editableVoxelSet_);
        const auto &world = IREntity::getComponent<C_WorldTransform>(editor.editableVoxelSet_);
        const auto source = voxelSetCellOrigin(set, world) + screenAlignmentSourceCell(editor);
        for (std::size_t i = 0; i < samples.size(); ++i) {
            events[i].screenPx_ = samples[i];
            if (IRInput::getMousePositionScreen() != vec2(samples[i]))
                continue;
            const auto hit = pickEditable();
            editor.alignmentSamplesSeen_ |= 1u << i;
            editor.alignmentSamplesMatch_ =
                editor.alignmentSamplesMatch_ && hit && hit->voxelPos_ == source &&
                hit->faceNormal_ == screenAlignmentCase(shotIndex).normal_;
        }
    }
}

namespace {

ivec3 clickOrbitSourceCell(const EditorState &editor) {
    const auto &set = IREntity::getComponent<C_VoxelSetNew>(editor.editableVoxelSet_);
    return ivec3(set.size_.x / 2 + 2, set.size_.y / 2 - 2, set.size_.z - 5);
}

vec2 clickOrbitAnchorIso(vec3 focus) {
    return IRRender::projectWorldToView(focus) + IRRender::getEffectiveCameraIso();
}

} // namespace

void prepareClickOrbit(EditorState &editor, int shotIndex) {
    auto &probe = editor.clickOrbit_;
    const auto phase = clickOrbitPhase(shotIndex);
    if (probe.shot_ != shotIndex) {
        probe.shot_ = shotIndex;
        if (phase == ClickOrbitPhase::BASELINE) {
            auto &set = IREntity::getComponent<C_VoxelSetNew>(editor.editableVoxelSet_);
            auto records = set.mutableAuthoredRecords();
            for (auto &record : records)
                record = C_Voxel{Color{0, 0, 0, 0}};
            if (!clickOrbitFloor(shotIndex)) {
                const auto center = clickOrbitSourceCell(editor);
                for (int z = -1; z <= 1; ++z)
                    for (int y = -1; y <= 1; ++y)
                        for (int x = -1; x <= 1; ++x)
                            records[IRMath::index3DtoIndex1D(center + ivec3(x, y, z), set.size_)] =
                                C_Voxel{kClickOrbitColor};
            }
            set.resyncAfterAuthoredEdits();
            probe.baseline_ = authoredVoxelFingerprint(set);
            probe.cursor_.reset();
            probe.heldFrames_ = 0;
            probe.heldStable_ = true;
            IRPrefab::Undo::clear();
            IRRender::setRotationPivotMode(IRRender::RotationPivotMode::CAMERA_CENTER);
            IRRender::setDebugOverlay(IRRender::DebugOverlayMode::UNLIT);
            editor.sculpt_.tool_ = SculptTool::BRUSH;
            editor.sculpt_.showGrid_ = true;
            editor.eraseMode_ = false;
        }
    }
    if (phase == ClickOrbitPhase::HELD) {
        ++probe.heldFrames_;
        probe.heldStable_ =
            probe.heldStable_ && IRRender::hasRotationPivotFocus() &&
            IRMath::length(IRRender::getRotationPivotFocus() - probe.focus_) < 0.001f &&
            IRMath::length(clickOrbitAnchorIso(probe.focus_) - probe.anchorIso_) < 0.001f;
    }
    ivec2 window{};
    IRWindow::getWindowSize(window);
    const auto preludeCursor = window / 2 + ivec2(90, 30);
    for (auto &event : editor.session_.segments_[shotIndex].events_) {
        if (event.type_ != IRVideo::GuiInputEvent::Type::MOVE)
            continue;
        if (phase == ClickOrbitPhase::BASELINE)
            event.screenPx_ = preludeCursor + (event.frameOffset_ == 0 ? ivec2(0) : ivec2(48, 16));
        else if (probe.cursor_) {
            event.screenPx_ = *probe.cursor_;
            if (phase == ClickOrbitPhase::HELD)
                event.screenPx_.x += (event.frameOffset_ + 1) * 8;
            else if (phase == ClickOrbitPhase::IDLE && clickOrbitPansAfterRelease(shotIndex))
                event.screenPx_ += event.frameOffset_ == 0 ? ivec2(0) : ivec2(48, 16);
            else if (phase == ClickOrbitPhase::IDLE)
                event.screenPx_.x += 30;
        }
    }
}

void prepareCameraGestures(EditorState &editor, int shotIndex) {
    if (editor.cameraGestureShot_ == shotIndex)
        return;
    editor.cameraGestureShot_ = shotIndex;
    const auto &test = Session::kCameraGestureCases[shotIndex / 4];
    const int phase = shotIndex % 4;
    auto &set = IREntity::getComponent<C_VoxelSetNew>(editor.editableVoxelSet_);
    const auto source = screenAlignmentSourceCell(editor);
    if (phase == 0) {
        set.deactivateAll();
        auto records = set.mutableAuthoredRecords();
        for (auto &record : records)
            record = C_Voxel{Color{0, 0, 0, 0}};
        records[IRMath::index3DtoIndex1D(source, set.size_)] = C_Voxel{Color{224, 64, 32, 255}};
        set.resyncAfterAuthoredEdits();
        IRPrefab::Undo::clear();
        editor.cameraGestureBaseline_ = authoredVoxelFingerprint(set);
        editor.cameraGestureExpected_ = editor.cameraGestureBaseline_;
        if (test.interrupt_ && test.tool_ == Session::CameraGestureTool::BRUSH) {
            std::vector<C_Voxel> expected(records.begin(), records.end());
            expected[IRMath::index3DtoIndex1D(source + ivec3(0, 0, -1), set.size_)] =
                C_Voxel{kPaletteColors[4]};
            editor.cameraGestureExpected_ = authoredVoxelFingerprint(expected);
        }
        editor.sculpt_.tool_ = static_cast<SculptTool>(test.tool_);
        editor.activeSwatchIdx_ = 4;
        editor.eraseMode_ = false;
        editor.sculpt_.showGrid_ = true;
        IRRender::setDebugOverlay(IRRender::DebugOverlayMode::UNLIT);
    }
    const auto &world = IREntity::getComponent<C_WorldTransform>(editor.editableVoxelSet_);
    const vec3 point = vec3(voxelSetCellOrigin(set, world) + source) + vec3(0, 0, -0.5f);
    const ivec2 cursor = IRRender::worldPos3DToMouseScreenPxExact(point);
    for (auto &event : editor.session_.segments_[shotIndex].events_) {
        if (event.type_ == IRVideo::GuiInputEvent::Type::MOVE)
            event.screenPx_ = cursor + (event.frameOffset_ == 0 ? ivec2(0) : ivec2(80, 0));
    }
}

void prepareShadowRotation(EditorState &editor, int shotIndex) {
    if (!editor.shadowRotationSeeded_) {
        auto &set = IREntity::getComponent<C_VoxelSetNew>(editor.editableVoxelSet_);
        editor.shadowRotationSeeded_ = seedShadowRotationScene(set);
        editor.shadowRotationFingerprint_ = authoredVoxelFingerprint(set);
        IRRender::setRotationPivotMode(IRRender::RotationPivotMode::ORIGIN);
        IRRender::setSunDirection(vec3(0.35f, 0.85f, -0.4f));
        IRRender::setSunIntensity(1.0f);
        IRRender::setSunAmbient(0.2f);
        IRRender::setAOEnabled(false);
    }
    editor.sculpt_.showGrid_ = false;
    hideSculptGhost(editor);
    IRRender::setDebugOverlay(IRRender::DebugOverlayMode::NONE);
    IRRender::setSunShadowsEnabled(shadowRotationShadowsEnabled(shotIndex));
    IREntity::forEachComponent<C_Widget>([](IREntity::EntityId id, C_Widget &) {
        IRPrefab::Widget::setVisible(id, false);
    });
}

void prepareSpatialNavigation(EditorState &editor, int shot) {
    if (editor.spatialShot_ == shot) {
        if (++editor.spatialPrepareFrames_ == 1)
            editor.spatialAnchorRasterCorrection_ = IRRender::cameraRasterCorrectionFramebufferPx();
        return;
    }
    editor.spatialShot_ = shot;
    editor.spatialPrepareFrames_ = 0;
    const auto &spec = Session::spatialNavigationCases()[shot];
    auto &set = IREntity::getComponent<C_VoxelSetNew>(editor.editableVoxelSet_);
    auto records = set.mutableAuthoredRecords();
    for (auto &voxel : records)
        voxel = C_Voxel{Color{0, 0, 0, 0}};
    const ivec3 center(set.size_.x / 2, set.size_.y / 2, set.size_.z - 3);
    for (int z = -2; z <= 0; ++z)
        for (int y = -2; y <= 2; ++y)
            for (int x = -2; x <= 2; ++x)
                records[IRMath::index3DtoIndex1D(center + ivec3(x, y, z), set.size_)] =
                    C_Voxel{Color{98, 175, 120, 255}};
    set.resyncAfterAuthoredEdits();
    editor.spatialFingerprint_ = authoredVoxelFingerprint(set);
    IRPrefab::Undo::clear();
    editor.navigation_ = NavigationPreferences{};
    editor.homeZoom_ = 4;
    editor.scrollZoomRate_ = .125f;
    editor.sculpt_.tool_ = SculptTool::BRUSH;
    editor.sculpt_.showGrid_ = true;
    IRRender::setDebugOverlay(IRRender::DebugOverlayMode::NORMALS);
    resetEditorView(editor);
    IRPrefab::Camera::setOrbitAngles(
        spec.initial_.azimuth_,
        spec.initial_.elevation_,
        spec.initial_.roll_
    );
    IRRender::setCameraZoom(spec.initialZoom_);
    editor.spatialCamera_ = IRRender::getCameraPosition2DIso();
    editor.spatialAnchorWindow_ =
        vec2(IRRender::guiTrixelToScreenPx(Session::spatialNavigationAim()));
    editor.spatialAnchor_ =
        IRRender::windowPointsToWorldPos3DAtViewDepth(editor.spatialAnchorWindow_, 0);
}

namespace Session {

IREntity::EntityId spatialNavigationEditableEntity(const EditorState &editor) {
    return editor.editableVoxelSet_;
}

bool evaluateSpatialNavigationEditorWitness(EditorState &editor, int shot, std::string &actual) {
    using Op = SpatialNavigationOperation;
    const auto operation = spatialNavigationCases()[shot].operation_;
    const auto fingerprint =
        authoredVoxelFingerprint(IREntity::getComponent<C_VoxelSetNew>(editor.editableVoxelSet_));
    bool valid = fingerprint.hash_ == editor.spatialFingerprint_.hash_ &&
                 fingerprint.active_ == editor.spatialFingerprint_.active_ &&
                 !IRPrefab::Undo::canUndo();
    actual = "authoredUnchanged=" + std::to_string(valid);
    if (operation == Op::PINCH || operation == Op::WHEEL) {
        const float error = IRMath::length(
            IRRender::worldPos3DToWindowPointsExact(editor.spatialAnchor_) -
            editor.spatialAnchorWindow_
        );
        actual += " anchorErrorPoints=" + std::to_string(error);
        valid = valid && error < .01f;
        const auto displayedDelta =
            IRRender::windowPointsToFramebufferPx(
                IRRender::worldPos3DToWindowPointsExact(editor.spatialAnchor_) -
                editor.spatialAnchorWindow_
            ) +
            IRRender::cameraRasterCorrectionFramebufferPx() - editor.spatialAnchorRasterCorrection_;
        actual += " displayedAnchorErrorPixels=" + std::to_string(displayedDelta.x) + "," +
                  std::to_string(displayedDelta.y);
        valid = valid &&
                IRMath::max(IRMath::abs(displayedDelta.x), IRMath::abs(displayedDelta.y)) <= 1.01f;
    }
    if (operation == Op::PRECISE_PAN || operation == Op::SPACE_PAN)
        valid = valid &&
                IRMath::length(IRRender::getCameraPosition2DIso() - editor.spatialCamera_) > .1f;
    if (operation == Op::ORBIT || operation == Op::UI_CROSSING)
        valid =
            valid && IRRender::hasRotationPivotFocus() &&
            IRMath::length(IRRender::getRotationPivotFocus() - editorPlaneCenter(editor)) < .001f;
    if (operation == Op::RESET_KEY || operation == Op::RESET_BUTTON) {
        std::string reset;
        valid = viewportHomeWitness(editor, reset) && valid;
        actual += " " + reset;
    }
    return valid;
}

bool viewportPlaneWitness(const EditorState &editor, int phase, std::string &actual) {
    std::vector<IRPrefab::WorldPrimitiveVertex> grid;
    appendConstructionGrid(editor.editableVoxelSet_, true, grid);
    if (grid.empty())
        return false;
    // Endpoints of the first and final grid lines are opposite floor corners.
    const vec3 center = (grid.front().position_ + grid.back().position_) * 0.5f;
    const bool centered = IRRender::hasRotationPivotFocus() &&
                          IRMath::length(IRRender::getRotationPivotFocus() - center) < 0.001f;
    const vec2 projected(IRRender::worldPos3DToMouseScreenPxExact(center));
    bool markerAtCenter = false;
    bool visible = false;
    IREntity::forEachComponent<C_ScreenSpaceMarker>([&](IREntity::EntityId,
                                                        const C_ScreenSpaceMarker &marker) {
        markerAtCenter = markerAtCenter || IRMath::length(marker.windowPoint_ - projected) <= 1.0f;
        visible = visible || marker.visible_;
    });
    actual = "planeFocus=" + std::to_string(centered) +
             " centerMarker=" + std::to_string(markerAtCenter);
    if (phase == 0)
        return centered && markerAtCenter;
    if (phase == 1)
        return IRRender::hasRotationPivotFocus() && !centered;
    return phase != 2 || !visible;
}

bool viewportHomeWitness(const EditorState &editor, std::string &actual) {
    const auto area = visibleEditorWorkarea();
    if (!area)
        return false;
    const vec3 center = editorPlaneCenter(editor);
    const float error = IRMath::length(
        vec2(IRRender::worldPos3DToMouseScreenPxExact(center)) -
        vec2(IRRender::guiTrixelToScreenPx(area->center()))
    );
    const float zoom = IRRender::getCameraZoom().x;
    const float expected = editor.homeZoom_ == 0 ? 7.75f : editor.homeZoom_;
    actual = "centerErrorPoints=" + std::to_string(error) + " zoom=" + std::to_string(zoom) +
             " expectedZoom=" + std::to_string(expected);
    return error <= 1.5f && IRMath::abs(zoom - expected) < 0.001f &&
           IRRender::hasRotationPivotFocus() && IRRender::getRotationPivotFocus() == center &&
           IRMath::abs(IRPrefab::Camera::getYaw()) < 0.0001f &&
           IRMath::abs(IRPrefab::Camera::getPitch()) < 0.0001f;
}

bool evaluateClickOrbitCheck(const void *context, std::string &actual) {
    const auto [editor, shot] = boundCheck<int>(context);
    const auto phase = clickOrbitPhase(shot);
    auto &probe = editor.clickOrbit_;
    const auto &set = IREntity::getComponent<C_VoxelSetNew>(editor.editableVoxelSet_);
    const auto &world = IREntity::getComponent<C_WorldTransform>(editor.editableVoxelSet_);
    const vec3 origin = vec3(voxelSetCellOrigin(set, world));
    const float yaw = IRPrefab::Camera::getYaw();
    const vec2 effective = IRRender::getEffectiveCameraIso();
    const bool hasFocus = IRRender::hasRotationPivotFocus();
    const vec3 focus = IRRender::getRotationPivotFocus();
    const auto fingerprint = authoredVoxelFingerprint(set);
    const bool spatialView = IRRender::isSpatialViewEnabled();
    bool passed = spatialView && fingerprint == probe.baseline_ &&
                  fingerprint.active_ == (clickOrbitFloor(shot) ? 0u : 27u) &&
                  !IRPrefab::Undo::canUndo() && !IRPrefab::Undo::canRedo() &&
                  IRRender::getRotationPivotMode() == IRRender::RotationPivotMode::CAMERA_CENTER;
    const auto framebuffer = IRRender::getViewport();
    ivec2 window{};
    IRWindow::getWindowSize(window);
    probe.pixels_.resize(static_cast<std::size_t>(framebuffer.x) * framebuffer.y * 4);
    passed = IRRender::readDefaultFramebuffer(
                 0,
                 0,
                 framebuffer.x,
                 framebuffer.y,
                 probe.pixels_.data()
             ) &&
             passed;
    int visibleMarkers = 0;
    bool markerMatches = true;
    IREntity::forEachComponent<C_ScreenSpaceMarker>([&](IREntity::EntityId entity,
                                                        const C_ScreenSpaceMarker &marker) {
        if (!marker.visible_)
            return;
        ++visibleMarkers;
        markerMatches = markerMatches && probe.cursor_ &&
                        IRMath::length(marker.windowPoint_ - vec2(*probe.cursor_)) < 0.001f &&
                        !IREntity::getComponentOptional<C_GizmoHandle>(entity) &&
                        !IREntity::getComponentOptional<C_HitBox2DGui>(entity);
    });
    float projectionError = 0.0f;
    vec2 projectionDelta(0.0f);
    float continuityError = 0.0f;
    vec2 panWindow(0.0f);
    const auto focusProjectionDelta = [&](vec2 cursor) {
        return IRRender::windowPointsToFramebufferPx(
                   IRRender::worldPos3DToWindowPointsExact(focus)
               ) -
               IRRender::windowPointsToFramebufferPx(cursor);
    };
    if (phase == ClickOrbitPhase::BASELINE) {
        passed =
            passed &&
            IRMath::abs(
                IRMath::wrapAnglePi(yaw - IRMath::radians(static_cast<float>(clickOrbitYaw(shot))))
            ) < 0.0002f;
        if (clickOrbitFloor(shot)) {
            const vec3 floorPoint = origin + vec3(
                                                 static_cast<float>(set.size_.x / 2 + 3),
                                                 static_cast<float>(set.size_.y / 2 - 3),
                                                 static_cast<float>(set.size_.z) - 0.5f
                                             );
            probe.cursor_ = IRRender::worldPos3DToMouseScreenPxExact(floorPoint);
        } else {
            passed = probe.selectSurfaceCursor(framebuffer, window) && passed;
        }
        passed = passed && visibleMarkers == 0 && probe.cursor_.has_value();
        if (!clickOrbitFloor(shot) && clickOrbitYaw(shot) == 30)
            passed = passed &&
                     IRMath::length(IRRender::getCameraPosition2DIso() - vec2(3.0f, -2.0f)) > 0.1f;
        if (!clickOrbitFloor(shot) && clickOrbitYaw(shot) == 67)
            passed = passed && IRRender::getCameraZoom().x > 4.0f;
        probe.yaw_ = yaw;
        probe.effective_ = effective;
    } else if (phase == ClickOrbitPhase::PRESSED) {
        continuityError = IRMath::length(effective - probe.effective_);
        projectionDelta =
            probe.cursor_ ? focusProjectionDelta(vec2(*probe.cursor_)) : vec2(1000.0f);
        projectionError = IRMath::length(projectionDelta);
        bool surface = false;
        if (clickOrbitFloor(shot)) {
            surface = IRMath::abs(focus.z - (origin.z + set.size_.z - 0.5f)) < 0.001f;
        } else {
            const vec3 relative = IRMath::abs(focus - origin - vec3(clickOrbitSourceCell(editor)));
            surface =
                relative.x <= 1.501f && relative.y <= 1.501f && relative.z <= 1.501f &&
                IRMath::min(
                    IRMath::abs(relative.x - 1.5f),
                    IRMath::min(IRMath::abs(relative.y - 1.5f), IRMath::abs(relative.z - 1.5f))
                ) < 0.002f;
        }
        passed = passed && hasFocus && surface && IRMath::abs(projectionDelta.x) <= 1.0f &&
                 IRMath::abs(projectionDelta.y) <= 1.0f && visibleMarkers == 1 && markerMatches &&
                 (clickOrbitReanchors(shot) || continuityError < 0.001f) &&
                 IRMath::abs(IRMath::wrapAnglePi(yaw - probe.yaw_)) < 0.0002f;
        probe.focus_ = focus;
        probe.anchorIso_ = clickOrbitAnchorIso(focus);
    } else if (phase == ClickOrbitPhase::HELD) {
        continuityError = IRMath::length(clickOrbitAnchorIso(probe.focus_) - probe.anchorIso_);
        passed = passed && hasFocus && visibleMarkers == 1 && markerMatches &&
                 probe.heldFrames_ > 3 && probe.heldStable_ && continuityError < 0.001f &&
                 IRMath::abs(IRMath::wrapAnglePi(yaw - probe.yaw_)) > 0.08f;
        probe.yaw_ = yaw;
        probe.effective_ = effective;
        probe.focusWindow_ = IRRender::worldPos3DToWindowPointsExact(focus);
    } else {
        continuityError = IRMath::length(effective - probe.effective_);
        const bool reanchor = phase == ClickOrbitPhase::IDLE && clickOrbitReanchors(shot);
        const bool pan = phase == ClickOrbitPhase::IDLE && clickOrbitPansAfterRelease(shot);
        passed = passed && hasFocus && visibleMarkers == 0 && (pan || continuityError < 0.001f) &&
                 IRMath::abs(IRMath::wrapAnglePi(yaw - probe.yaw_)) < 0.0002f &&
                 !editor.sculpt_.dragging_ && !editor.fillTool_.dragging_;
        if (pan) {
            panWindow = IRRender::worldPos3DToWindowPointsExact(focus) - probe.focusWindow_;
            projectionError = IRMath::length(panWindow - vec2(48.0f, 16.0f));
            passed = passed && projectionError < 0.01f;
        }
        if (reanchor) {
            projectionDelta = probe.cursor_
                                  ? focusProjectionDelta(vec2(*probe.cursor_ + ivec2(30, 0)))
                                  : vec2(1000.0f);
            projectionError = IRMath::length(projectionDelta);
            passed = passed && IRMath::length(focus - probe.focus_) > 0.1f &&
                     IRMath::abs(projectionDelta.x) <= 1.0f &&
                     IRMath::abs(projectionDelta.y) <= 1.0f;
        } else {
            passed = passed && IRMath::length(focus - probe.focus_) < 0.001f;
        }
    }
    int markerPixels = 0;
    float markerError = 0.0f;
    vec2 markerDrift(0.0f);
    if (phase == ClickOrbitPhase::PRESSED || phase == ClickOrbitPhase::HELD) {
        vec2 pixelSum(0.0f);
        for (int y = 0; y < framebuffer.y; ++y) {
            for (int x = 0; x < framebuffer.x; ++x) {
                const auto offset = (static_cast<std::size_t>(y) * framebuffer.x + x) * 4;
                if (probe.pixels_[offset] != IRPrefab::CursorPivot::kIndicatorColor.red_ ||
                    probe.pixels_[offset + 1] != IRPrefab::CursorPivot::kIndicatorColor.green_ ||
                    probe.pixels_[offset + 2] != IRPrefab::CursorPivot::kIndicatorColor.blue_)
                    continue;
                ++markerPixels;
                pixelSum += vec2(x, y) + vec2(0.5f);
            }
        }
        if (markerPixels > 0 && probe.cursor_) {
            const vec2 centroid = pixelSum / static_cast<float>(markerPixels);
            const vec2 clickedPixel = vec2(*probe.cursor_) * vec2(framebuffer) / vec2(window);
            markerError = IRMath::length(centroid - clickedPixel);
            if (phase == ClickOrbitPhase::PRESSED)
                probe.markerCentroid_ = centroid;
            else
                markerDrift = centroid - probe.markerCentroid_;
        } else {
            markerError = 1000.0f;
        }
        passed = passed && markerError <= 2.0f && IRMath::abs(markerDrift.x) <= 1.0f &&
                 IRMath::abs(markerDrift.y) <= 1.0f;
    }
    // The harness applies each shot's view before its events. Carry the actual
    // live view across gesture phases so it cannot reset away a release jump.
    if (shot + 1 < kClickOrbitShotCount && clickOrbitPhase(shot + 1) != ClickOrbitPhase::BASELINE) {
        auto &next = editor.session_.shots_[static_cast<std::size_t>(shot + 1)].render_;
        next.zoom_ = IRRender::getCameraZoom().x;
        next.cameraIso_ = IRRender::getCameraPosition2DIso();
        next.yawRadians_ = yaw;
        next.hasPivotFocus_ = hasFocus;
        next.pivotFocusWorld_ = focus;
    }
    actual = "cells=" + std::to_string(fingerprint.active_) + " yaw=" + std::to_string(yaw) +
             " spatial=" + std::to_string(spatialView) +
             " focus=" + (clickOrbitFloor(shot) ? "floor" : "solid") + " gesture=" +
             (clickOrbitButton(shot) == IRInput::kMouseButtonLeft ? "alt_left" : "ctrl_middle") +
             " continuity=" + std::to_string(continuityError) +
             " projection_px=" + std::to_string(projectionError) +
             " projection_delta_px=" + std::to_string(projectionDelta.x) + "," +
             std::to_string(projectionDelta.y) + " pan_window=" + std::to_string(panWindow.x) +
             "," + std::to_string(panWindow.y) + " markers=" + std::to_string(visibleMarkers) +
             " marker_pixels=" + std::to_string(markerPixels) +
             " marker_error_px=" + std::to_string(markerError) +
             " marker_drift_px=" + std::to_string(markerDrift.x) + "," +
             std::to_string(markerDrift.y) + " held_frames=" + std::to_string(probe.heldFrames_) +
             " held_stable=" + std::to_string(probe.heldStable_);
    return passed;
}

bool evaluateCameraGestureCheck(const void *context, std::string &actual) {
    const auto [editor, shot] = boundCheck<int>(context);
    const int phase = shot % 4;
    const auto &test = kCameraGestureCases[shot / 4];
    const auto &set = IREntity::getComponent<C_VoxelSetNew>(editor.editableVoxelSet_);
    const auto fingerprint = authoredVoxelFingerprint(set);
    const bool interruptedBrush =
        test.interrupt_ && test.tool_ == Session::CameraGestureTool::BRUSH;
    const std::size_t heldCount = interruptedBrush ? 2u : 1u;
    const bool undo = IRPrefab::Undo::canUndo();
    bool passed = true;
    if (phase == 0) {
        const bool cameraMoved = test.cameraButton_ == IRInput::kKeyButtonSpace
                                     ? IRMath::length(IRRender::getCameraPosition2DIso()) > 0.01f
                                     : IRMath::abs(IRPrefab::Camera::getYaw()) > 0.01f;
        passed = cameraMoved && !editor.fillTool_.ghostVisible_ &&
                 fingerprint.active_ == heldCount && undo == interruptedBrush &&
                 fingerprint == editor.cameraGestureExpected_;
        editor.cameraGestureHeld_ = fingerprint;
        editor.cameraGestureHistory_ = undo;
    } else if (phase == 1) {
        passed = fingerprint == editor.cameraGestureHeld_ && undo == editor.cameraGestureHistory_ &&
                 !editor.sculpt_.dragging_ && !editor.fillTool_.dragging_;
    } else if (phase == 2) {
        passed =
            fingerprint.active_ == (test.tool_ == CameraGestureTool::PAINT ? 1u : heldCount + 1u) &&
            fingerprint != editor.cameraGestureHeld_ && undo;
    } else {
        passed = fingerprint == editor.cameraGestureHeld_ && undo == interruptedBrush &&
                 IRPrefab::Undo::canRedo();
    }
    actual = "cells=" + std::to_string(fingerprint.active_) +
             " yaw=" + std::to_string(IRPrefab::Camera::getYaw()) +
             " undo=" + std::to_string(undo) +
             " ghost=" + std::to_string(editor.fillTool_.ghostVisible_) +
             " hash=" + std::to_string(fingerprint.hash_);
    return passed;
}

bool evaluateShadowRotationCheck(const void *context, std::string &actual) {
    const auto [editor, shot] = boundCheck<int>(context);
    const auto &set = IREntity::getComponent<C_VoxelSetNew>(editor.editableVoxelSet_);
    const auto fingerprint = authoredVoxelFingerprint(set);
    const float yaw = IRPrefab::Camera::getYaw();
    const float expectedYaw = IRMath::radians(shadowRotationYawDegrees(shot));
    actual = "active=" + std::to_string(fingerprint.active_) +
             " hash=" + std::to_string(fingerprint.hash_) + " yaw=" + std::to_string(yaw) +
             " shadows=" + std::to_string(IRRender::getSunShadowsEnabled()) +
             " surface=" + std::to_string(IRPrefab::PerAxisSurfaceLighting::isEnabled());
    return editor.shadowRotationSeeded_ && fingerprint.active_ == 219 &&
           fingerprint == editor.shadowRotationFingerprint_ &&
           IRMath::abs(IRMath::wrapAnglePi(yaw - expectedYaw)) < 0.0002f &&
           IRRender::getSunShadowsEnabled() == shadowRotationShadowsEnabled(shot) &&
           !IRRender::getAOEnabled();
}

bool evaluateScreenAlignmentCheck(const void *context, std::string &actual) {
    const auto [editor, shot] = boundCheck<int>(context);
    const auto framebuffer = IRRender::getViewport();
    ivec2 window{};
    IRWindow::getWindowSize(window);
    auto &pixels = editor.alignmentPixels_;
    pixels.resize(static_cast<std::size_t>(framebuffer.x) * framebuffer.y * 4);
    const bool captured =
        IRRender::readDefaultFramebuffer(0, 0, framebuffer.x, framebuffer.y, pixels.data());
    const bool valid = captured && editor.alignmentProbe_.capture(
                                       shot,
                                       pixels,
                                       framebuffer,
                                       window,
                                       IRRender::projectWorldToView(vec3(0, 0, .5f)) *
                                           IRRender::getTriangleStepSizeScreen()
                                   );
    actual = editor.alignmentProbe_.result(shot / kScreenAlignmentPhaseCount);
    const auto phase = screenAlignmentPhase(shot);
    if (phase == ScreenAlignmentPhase::HOVER) {
        const auto hit = pickEditable();
        const auto &set = IREntity::getComponent<C_VoxelSetNew>(editor.editableVoxelSet_);
        const auto &world = IREntity::getComponent<C_WorldTransform>(editor.editableVoxelSet_);
        const auto source = voxelSetCellOrigin(set, world) + screenAlignmentSourceCell(editor);
        const auto normal = screenAlignmentCase(shot).normal_;
        const auto target = source + normal;
        actual +=
            hit ? " hit=" + std::to_string(hit->voxelPos_.x) + "," +
                      std::to_string(hit->voxelPos_.y) + "," + std::to_string(hit->voxelPos_.z) +
                      " normal=" + std::to_string(hit->faceNormal_.x) + "," +
                      std::to_string(hit->faceNormal_.y) + "," + std::to_string(hit->faceNormal_.z)
                : " no-hit";
        actual += " samples_seen=" + std::to_string(editor.alignmentSamplesSeen_) +
                  " samples_match=" + (editor.alignmentSamplesMatch_ ? "yes" : "no");
        return valid && editor.alignmentSamplesSeen_ == 31u && editor.alignmentSamplesMatch_ &&
               hit && hit->voxelPos_ == source && hit->faceNormal_ == normal &&
               editor.fillTool_.ghostVisible_ &&
               editor.fillTool_.ghostBox_.center_ == vec3(target) &&
               !IRRender::isHoveredTrixelVisible();
    }
    if (phase == ScreenAlignmentPhase::FLOOR_HOVER) {
        const auto &set = IREntity::getComponent<C_VoxelSetNew>(editor.editableVoxelSet_);
        const auto &world = IREntity::getComponent<C_WorldTransform>(editor.editableVoxelSet_);
        const auto target = voxelSetCellOrigin(set, world) + screenAlignmentSourceCell(editor);
        actual += " ghost=" + std::to_string(editor.fillTool_.ghostBox_.center_.x) + "," +
                  std::to_string(editor.fillTool_.ghostBox_.center_.y) + "," +
                  std::to_string(editor.fillTool_.ghostBox_.center_.z);
        return valid && editor.fillTool_.ghostVisible_ &&
               editor.fillTool_.ghostBox_.center_ == vec3(target);
    }
    if (phase == ScreenAlignmentPhase::COMMIT || phase == ScreenAlignmentPhase::FLOOR_COMMIT) {
        const auto &set = IREntity::getComponent<C_VoxelSetNew>(editor.editableVoxelSet_);
        const auto target =
            screenAlignmentSourceCell(editor) +
            (phase == ScreenAlignmentPhase::COMMIT ? screenAlignmentCase(shot).normal_ : ivec3(0));
        const auto color = set.voxels()[IRMath::index3DtoIndex1D(target, set.size_)].color_;
        actual += " placed_alpha=" + std::to_string(color.alpha_);
        return valid && color.alpha_ != 0 && color.red_ == 60 && color.green_ == 200 &&
               color.blue_ == 120;
    }
    return valid;
}

} // namespace Session

} // namespace IRVoxelEditor
