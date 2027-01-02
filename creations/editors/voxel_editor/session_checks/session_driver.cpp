#include "session_checks.hpp"

#include "../editor_operations.hpp"

#include <irreden/render/depth_tested_owner.hpp>

namespace IRVoxelEditor {

void bindAssertions(EditorState &editor, std::span<IRPrefab::GuiTest::Assertion> assertions) {
    for (IRPrefab::GuiTest::Assertion &assertion : assertions) {
        if (assertion.predicate_ != nullptr)
            assertion.context_ = &editor.checkBindings_.emplace_back(editor, assertion.context_);
    }
}

void bindSessionChecks(EditorState &editor) {
    for (Session::Segment &segment : editor.session_.segments_)
        bindAssertions(editor, segment.assertions_);
}

// Per-frame driver for an authoring session. Resolves this
// segment's cursor aims against the shot's live camera — the world→screen
// mapping reads zoom / iso offset / letterbox, so the pixel cannot be baked at
// recipe-build time — then evaluates the segment's occupancy assertions. The
// write is idempotent across the shot's frames and lands before the harness's
// event phase on the same tick, so the scheduled MOVE injects the fresh pixel
// (same ordering the probe-map shots rely on).
void onSessionAssertFrame(EditorState &editor, int shotIndex, bool isCaptureFrame) {
    if (shotIndex < 0 || shotIndex >= static_cast<int>(editor.session_.segments_.size()))
        return;
    if (editor.sessionId_ == Session::Id::ARRAY_WORKFLOW)
        prepareArrayWorkflow(editor, shotIndex);
    if (editor.sessionId_ == Session::Id::SHAPES_ERASE)
        prepareShapesErase(editor);
    if (editor.sessionId_ == Session::Id::LOD_WORKFLOW)
        prepareLodWorkflowShot(editor);
    if (editor.sessionId_ == Session::Id::REGION_TOOLS)
        prepareRegionTools(editor, shotIndex);
    if (editor.sessionId_ == Session::Id::CAMERA_GESTURES)
        prepareCameraGestures(editor, shotIndex);
    if (editor.sessionId_ == Session::Id::CLICK_ORBIT)
        prepareClickOrbit(editor, shotIndex);
    if (editor.sessionId_ == Session::Id::SCREEN_ALIGNMENT)
        prepareScreenAlignment(editor, shotIndex);
    if (editor.sessionId_ == Session::Id::SHADOW_ROTATION)
        prepareShadowRotation(editor, shotIndex);
    if (editor.sessionId_ == Session::Id::SPATIAL_NAVIGATION)
        prepareSpatialNavigation(editor, shotIndex);
    if (editor.sessionId_ == Session::Id::HELP_TEXT)
        prepareHelpText(editor, shotIndex);
    if (shotIndex != editor.sessionAssertShotIndex_) {
        editor.sessionAssertShotIndex_ = shotIndex;
        editor.sessionAssertFrame_ = 0;
    } else {
        ++editor.sessionAssertFrame_;
    }
    Session::Segment &segment = editor.session_.segments_[shotIndex];
    IRPrefab::DepthTestedOwner::setArmed(
        segment.capturesDepthTestedOwners_ && IRRender::isSpatialViewEnabled()
    );
    for (const Session::AimFixup &aim : segment.aims_) {
        segment.events_[static_cast<std::size_t>(aim.eventIndex_)].screenPx_ =
            IRRender::worldPos3DToMouseScreenPxExact(aim.worldPoint_);
    }
    // Widget aims resolve through the GUI-canvas mapping instead — the canvas is
    // sized from the live framebuffer, so a swatch's screen pixel is no more
    // bakeable at recipe-build time than a scene voxel's is.
    for (const Session::GuiAimFixup &aim : segment.guiAims_) {
        IRMath::vec2 guiPoint = aim.guiTrixel_;
        if (editor.sessionId_ == Session::Id::ACTIONS_WORKFLOW ||
            editor.sessionId_ == Session::Id::ACTIONS_RESTART)
            guiPoint += IRMath::vec2(actionsWindowOrigin());
        segment.events_[static_cast<std::size_t>(aim.eventIndex_)].screenPx_ =
            IRRender::guiTrixelToScreenPx(
                resolveHelpControlAim(resolveWorkspaceAim(editor, guiPoint))
            );
    }
    if (editor.sessionId_ == Session::Id::SPATIAL_NAVIGATION)
        Session::resolveSpatialNavigationDragAims(segment, shotIndex);
    for (auto &event : segment.events_) {
        if (event.type_ == IRVideo::GuiInputEvent::Type::POINTER_GESTURE)
            event.pointerGesture_.windowPoint_ = IRMath::dvec2(event.screenPx_);
    }
    if (segment.sceneUiPressCheck_ != nullptr) {
        for (Session::SceneUiPress &press : segment.sceneUiPressCheck_->presses_) {
            if (press.sampled_ || press.sampleFrame_ != editor.sessionAssertFrame_)
                continue;
            press.sampled_ = true;
            press.landedOnUi_ = cursorOverEditorUi(editor);
            press.guiPoint_ = IRPrefab::Layout::mousePositionInGuiTrixels();
        }
    }
    IRPrefab::GuiTest::onFrame(
        editor.guiAssertLatch_,
        shotIndex,
        isCaptureFrame,
        segment.label_.c_str(),
        segment.assertions_.data(),
        static_cast<int>(segment.assertions_.size())
    );
}

} // namespace IRVoxelEditor
