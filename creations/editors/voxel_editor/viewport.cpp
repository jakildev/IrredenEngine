#include "viewport.hpp"

#include "document/document.hpp"
#include "panels/panel_dependencies.hpp"
#include "tools/tools.hpp"

namespace IRVoxelEditor {

using namespace IRComponents;
using namespace IRMath;

// World cell of `set`'s cell (0,0,0). A set's translation is its anchor, not
// its minimum corner, so every world-to-cell conversion goes through here.
ivec3 voxelSetCellOrigin(const C_VoxelSetNew &set, const C_WorldTransform &worldTransform) {
    return IRMath::roundVec3HalfUp(worldTransform.translation_ + voxelSetLocalOrigin(set));
}

void resetEditorView(EditorState &editor) {
    if (authoringInteractionBlocked(editor))
        return;
    const auto center = editorPlaneCenter(editor);
    IRPrefab::Camera::setYawPitch(0.0f, 0.0f);
    IRPrefab::CursorPivot::setFocusPreservingView(center);
    if (editor.homeZoom_ > 0.0f)
        IRRender::setCameraZoom(editor.homeZoom_);
    const auto area = visibleEditorWorkarea();
    const vec2 target = area ? area->center() : vec2(IRPrefab::Layout::guiCanvasSize()) * 0.5f;
    moveEditorViewBy(
        vec2(IRRender::guiTrixelToScreenPx(target)) -
        vec2(IRRender::worldPos3DToMouseScreenPxExact(center))
    );
}

std::optional<vec3> resolveOrbitFocus(EditorState &editor, IREntity::EntityId) {
    if (const auto hit = pickEditable())
        return hit->worldHitPos_;
    if (editor.shapesPanel_.visible() && !editor.eraseMode_)
        return IRPrefab::CursorPivot::resolveFloorWorld(editorStampPlane(editor).center().z);
    const auto entity = editor.editableVoxelSet_;
    if (entity == IREntity::kNullEntity)
        return std::nullopt;
    const auto set = IREntity::getComponentOptional<C_VoxelSetNew>(entity);
    const auto world = IREntity::getComponentOptional<C_WorldTransform>(entity);
    if (!set || !world)
        return std::nullopt;
    const float floorHeight =
        static_cast<float>(
            voxelSetCellOrigin(*set.value(), *world.value()).z + set.value()->size_.z
        ) -
        0.5f;
    return IRPrefab::CursorPivot::resolveFloorWorld(floorHeight);
}

// World point of set-local point @p local under the part's whole world
// transform: the point REBUILD_GRID_VOXELS carries cell @p local to, scaled
// and turned about the translation. At identity it is the cell origin plus
// @p local.
vec3 voxelSetLocalToWorld(
    const C_VoxelSetNew &set, const C_WorldTransform &worldTransform, vec3 local
) {
    const vec3 fromPivot =
        vec3(voxelSetCellOrigin(set, worldTransform)) - worldTransform.translation_ + local;
    return worldTransform.translation_ +
           IRMath::rotateVectorByQuat(worldTransform.scale_ * fromPivot, worldTransform.rotation_);
}

// Inverse of voxelSetLocalToWorld; none for a set scaled to zero on an axis.
std::optional<vec3>
voxelSetWorldToLocal(const C_VoxelSetNew &set, const C_WorldTransform &worldTransform, vec3 world) {
    const vec3 scale = worldTransform.scale_;
    if (scale.x == 0.0f || scale.y == 0.0f || scale.z == 0.0f)
        return std::nullopt;
    const vec3 fromPivot = IRMath::rotateVectorByQuat(
                               world - worldTransform.translation_,
                               IRMath::quatInverse(worldTransform.rotation_)
                           ) /
                           scale;
    return fromPivot -
           (vec3(voxelSetCellOrigin(set, worldTransform)) - worldTransform.translation_);
}

// Computes the local index inside `set` for a world voxel position.
// Returns true and writes `outLocal`/`outFlat` if the target lies in
// the set's bounds; false otherwise.
bool worldVoxelToLocal(
    const C_VoxelSetNew &set,
    const C_WorldTransform &worldTransform,
    ivec3 worldVoxel,
    ivec3 &outLocal,
    std::size_t &outFlat
) {
    if (set.numVoxels_ <= 0 || set.voxels_.empty()) {
        return false;
    }
    outLocal = worldVoxel - voxelSetCellOrigin(set, worldTransform);
    if (outLocal.x < 0 || outLocal.x >= set.size_.x || outLocal.y < 0 ||
        outLocal.y >= set.size_.y || outLocal.z < 0 || outLocal.z >= set.size_.z) {
        return false;
    }
    outFlat = static_cast<std::size_t>(IRMath::index3DtoIndex1D(outLocal, set.size_));
    return outFlat < set.voxels_.size();
}

bool cursorOverModuleUi(EditorState &editor) {
    const vec2 cursor = IRPrefab::Layout::mousePositionInGuiTrixels();
    if (widgetContainsCursor(editor.componentsPanel_, cursor) ||
        widgetContainsCursor(editor.recipesPanel_, cursor))
        return true;
    for (const DockedModulePanel &docked : editor.dockedModulePanels_) {
        if (widgetContainsCursor(docked.panel_, cursor))
            return true;
    }
    return false;
}

bool cursorOverPartSizePanel(EditorState &editor) {
    return widgetContainsCursor(
        editor.partSizePanel_,
        IRPrefab::Layout::mousePositionInGuiTrixels()
    );
}

void panEditorView(vec2 windowDelta) {
    const auto delta =
        IRRender::windowPointsToFramebufferPx(windowDelta) / IRRender::getTriangleStepSizeScreen();
    IRRender::setCameraPosition2DIso(IRRender::getCameraPosition2DIso() + delta);
}

void zoomEditorAt(vec2 windowPoint, float octaves) {
    const auto anchor = IRRender::windowPointsToWorldPos3DAtViewDepth(windowPoint, 0.0f);
    const float zoom = IRMath::pow(
        2.0f,
        IRMath::clamp(
            IRMath::log2(IRRender::getCameraZoom().x) + octaves,
            IRMath::log2(IRConstants::kTrixelCanvasZoomMin.x),
            IRMath::log2(IRConstants::kTrixelCanvasZoomMax.x)
        )
    );
    IRRender::setCameraZoom(zoom);
    panEditorView(windowPoint - IRRender::worldPos3DToWindowPointsExact(anchor));
}

void updateSpatialViewportScroll(EditorState &editor, RotateParams &state) {
    using Phase = IRInput::PointerGesturePhase;
    const auto now = IRTime::Clock::now();
    if (state.scrollOrbit_ && !state.pointerStream_[0] &&
        now - state.lastScroll_ > IRTime::MilliSeconds(180)) {
        state.anchor_.end();
        state.scrollOrbit_ = false;
    }
    const bool buttonNavigating = state.dragging_ || state.buttonNavigation_.poll();
    for (const auto &event : IRInput::pointerGestures()) {
        const bool magnify = event.kind_ == IRInput::PointerGestureKind::MAGNIFY;
        const std::size_t stream = magnify ? 1 : 0;
        const bool ended = IRWindow::hasGesturePhase(event.phase_, Phase::ENDED) ||
                           IRWindow::hasGesturePhase(event.phase_, Phase::CANCELLED);
        const bool began = IRWindow::hasGesturePhase(event.phase_, Phase::BEGAN);
        const bool phased = event.phase_ != Phase::NONE;
        const auto canStart = [&]() {
            const auto point = IRRender::windowPointsToGuiTrixel(vec2(event.windowPoint_));
            if (authoringInteractionBlocked(editor) || editor.docks_.contains(point))
                return false;
            bool hit = false;
            IREntity::forEachComponent<C_Widget>([&](IREntity::EntityId id,
                                                     const C_Widget &widget) {
                if (!hit && widget.visible_)
                    hit = widgetContainsCursor(id, point);
            });
            return !hit;
        };
        if (began || (phased && !state.pointerStream_[stream] && !ended)) {
            state.pointerStream_[stream] = true;
            state.pointerOwned_[stream] = canStart() && !buttonNavigating;
        }
        const bool owned = state.pointerStream_[stream] ? state.pointerOwned_[stream] : canStart();
        const bool blocked = !owned || buttonNavigating || authoringInteractionBlocked(editor);
        if (blocked) {
            state.anchor_.end();
            state.scrollOrbit_ = false;
        }
        if (ended) {
            state.pointerStream_[stream] = false;
            state.pointerOwned_[stream] = false;
            if (!magnify) {
                state.anchor_.end();
                state.scrollOrbit_ = false;
            }
        }
        // Momentum belongs to the OS scroll animation, not to a held camera gesture.
        if (blocked || event.momentumPhase_ != Phase::NONE ||
            IRWindow::hasGesturePhase(event.phase_, Phase::CANCELLED))
            continue;
        editor.sculpt_.viewportScrolled_ = true;
        const auto &preferences = editor.navigation_;
        if (event.kind_ == IRInput::PointerGestureKind::MAGNIFY) {
            zoomEditorAt(
                vec2(event.windowPoint_),
                static_cast<float>(event.magnification_) * preferences.pinchZoomRate_
            );
            continue;
        }
        const bool trackpad = preferences.scrollMode_ == NavigationScrollMode::TRACKPAD ||
                              (preferences.scrollMode_ == NavigationScrollMode::AUTO &&
                               event.source_ == IRInput::PointerGestureSource::PRECISE_SCROLL);
        const auto delta = vec2(event.scroll_);
        if (delta == vec2(0))
            continue;
        if (!trackpad) {
            state.anchor_.end();
            state.scrollOrbit_ = false;
            zoomEditorAt(vec2(event.windowPoint_), delta.y * editor.scrollZoomRate_);
            continue;
        }
        if ((event.modifiers_ & IRInput::kModifierShift) != 0) {
            state.anchor_.end();
            state.scrollOrbit_ = false;
            panEditorView(delta * (10.0f * preferences.panSensitivity_));
            continue;
        }
        if (!state.scrollOrbit_) {
            const auto center = editorPlaneCenter(editor);
            state.anchor_.beginAt(center, IRRender::worldPos3DToWindowPointsExact(center), true);
            state.scrollOrbit_ = true;
        }
        auto orbit = IRPrefab::Camera::getOrbitAngles();
        IRPrefab::Camera::setOrbitAngles(
            orbit.azimuth_ + delta.x * preferences.orbitSensitivity_,
            orbit.elevation_ + delta.y * preferences.orbitSensitivity_,
            orbit.roll_
        );
        state.anchor_.indicatorWindowPoint_ =
            IRRender::worldPos3DToWindowPointsExact(state.anchor_.focusWorld_);
        state.anchor_.updateIndicator();
        state.lastScroll_ = now;
        if (ended) {
            state.anchor_.end();
            state.scrollOrbit_ = false;
        }
    }
}

void updateViewportScroll(EditorState &editor, RotateParams &state) {
    editor.sculpt_.viewportScrolled_ = false;
    if (IRRender::isSpatialViewEnabled()) {
        updateSpatialViewportScroll(editor, state);
        return;
    }
    const bool buttonNavigating = state.buttonNavigation_.poll();
    const vec2 delta = IRInput::scrollOffset();
    if (delta == vec2(0) && !state.scrollOrbit_)
        return;
    const auto now = IRTime::Clock::now();
    const auto mouse = IRPrefab::Layout::mousePositionInGuiTrixels();
    const bool blocked =
        documentInteractionBlocked(editor) || editor.docks_.contains(mouse) ||
        editor.lodPreview_.active() || state.dragging_ ||
        IRInput::checkKeyMouseButton(IRInput::kMouseButtonRight, IRInput::PRESSED) ||
        buttonNavigating || IRPrefab::Widget::hoveredWidget() != IREntity::kNullEntity ||
        (editor.documentsEnabled_ && editor.documentPanel_.containsCursor(mouse)) ||
        editor.hierarchy_.containsCursor(mouse) || cursorOverPartSizePanel(editor) ||
        cursorOverModuleUi(editor) || widgetContainsCursor(editor.helpPanel_, mouse);
    // GLFW scroll offsets have no gesture-end phase. Retain a single pivot
    // across samples and retire its marker when the stream goes quiet.
    if (blocked || now - state.lastScroll_ > IRTime::MilliSeconds(180)) {
        if (state.scrollOrbit_)
            state.anchor_.end();
        state.scrollOrbit_ = false;
    }
    if (blocked || delta == vec2(0))
        return;
    state.lastScroll_ = now;
    editor.sculpt_.viewportScrolled_ = true;
    if (IRMath::abs(delta.x) > IRMath::abs(delta.y)) {
        if (!state.scrollOrbit_ || !IRRender::hasRotationPivotFocus() ||
            IRRender::getRotationPivotFocus() != state.anchor_.focusWorld_) {
            const vec3 center = editorPlaneCenter(editor);
            state.anchor_
                .beginAt(center, vec2(IRRender::worldPos3DToMouseScreenPxExact(center)), true);
            state.scrollOrbit_ = true;
        }
        constexpr float kRadiansPerScrollUnit = 0.04f;
        IRPrefab::Camera::rotateYaw(delta.x * kRadiansPerScrollUnit);
        state.anchor_.indicatorWindowPoint_ =
            vec2(IRRender::worldPos3DToMouseScreenPxExact(state.anchor_.focusWorld_));
        state.anchor_.updateIndicator();
        return;
    }
    if (state.scrollOrbit_) {
        state.anchor_.end();
        state.scrollOrbit_ = false;
    }
    const float logZoom =
        IRMath::log2(IRRender::getCameraZoom().x) + delta.y * editor.scrollZoomRate_;
    IRRender::setCameraZoom(
        IRMath::pow(
            2.0f,
            IRMath::clamp(
                logZoom,
                IRMath::log2(IRConstants::kTrixelCanvasZoomMin.x),
                IRMath::log2(IRConstants::kTrixelCanvasZoomMax.x)
            )
        )
    );
}

bool cursorOverEditorUi(EditorState &editor) {
    const IRMath::vec2 cursor = IRPrefab::Layout::mousePositionInGuiTrixels();
    if (editor.shapesPanel_.containsCursor(cursor) || editor.docks_.contains(cursor) ||
        IRPrefab::Widget::hoveredWidget() != IREntity::kNullEntity ||
        editor.hierarchy_.containsCursor(cursor) ||
        guiPointInRect(cursor, kSculptToolbarPos, kSculptToolbarSize) ||
        IRPrefab::Widget::isHovered(editor.palettePanel_) ||
        IRPrefab::Widget::isHovered(editor.layerPanel_) ||
        IRPrefab::Widget::isHovered(editor.partsPanel_) ||
        IRPrefab::Widget::isHovered(editor.lodPanel_) ||
        IRPrefab::Widget::isHovered(editor.arrayPanel_) ||
        IRPrefab::Widget::isHovered(editor.arrayTypeList_) ||
        IRPrefab::Widget::isHovered(editor.arrayCountSlider_) ||
        IRPrefab::Widget::isHovered(editor.arrayDistanceSlider_) ||
        IRPrefab::Widget::isHovered(editor.arrayStepYSlider_) ||
        IRPrefab::Widget::isHovered(editor.arrayStepZSlider_) ||
        IRPrefab::Widget::isHovered(editor.arrayYawSlider_) ||
        IRPrefab::Widget::isHovered(editor.arrayApplyButton_) ||
        IRPrefab::Widget::isHovered(editor.bakePanel_) ||
        IRPrefab::Widget::isHovered(editor.bonePaint_.bonePanel_) ||
        IRPrefab::Widget::isHovered(editor.skeletonPanel_) ||
        (editor.documentsEnabled_ && editor.documentPanel_.containsCursor(cursor)) ||
        cursorOverPartSizePanel(editor) || cursorOverModuleUi(editor)) {
        return true;
    }
    for (IREntity::EntityId swatch : editor.paletteSwatches_) {
        if (IRPrefab::Widget::isHovered(swatch))
            return true;
    }
    for (IREntity::EntityId swatch : editor.bonePaint_.boneSwatches_) {
        if (IRPrefab::Widget::isHovered(swatch))
            return true;
    }
    return false;
}

} // namespace IRVoxelEditor
