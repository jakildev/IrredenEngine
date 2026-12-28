#include "controller_systems.hpp"

#include "../document/document.hpp"
#include "../panels/panel_dependencies.hpp"
#include "../viewport.hpp"

namespace IRVoxelEditor {

using namespace IRComponents;
using namespace IRMath;

namespace {

static void updateSwatchSelection(const std::vector<IREntity::EntityId> &swatches, int &activeIdx) {
    const int n = static_cast<int>(swatches.size());
    for (int i = 0; i < n; ++i) {
        if (IRPrefab::Widget::wasClicked(swatches[i])) {
            activeIdx = i;
            break;
        }
    }
    for (int i = 0; i < n; ++i) {
        IRPrefab::Widget::setColorSwatchSelected(swatches[i], i == activeIdx);
    }
}

} // namespace

RenderControllerSystems createRenderControllerSystems(EditorState &editor) {
    auto dockRenderSystem = IRSystem::createFrameSystem(
        "EditorDockBackdrop",
        []() {},
        [&editor]() {
            auto &canvas =
                IREntity::getComponent<C_TriangleCanvasTextures>(IRRender::getCanvas("gui"));
            const auto &theme = IRPrefab::Widget::defaultTheme();
            const auto themeText = IRPrefab::Widget::detail::resolveThemeText(theme);
            IRVoxelEditor::fitToolbar(editor, themeText);
            editor.docks_.fitTitleBars(themeText, theme);
            editor.docks_.draw(canvas);
        }
    );
    auto helpRenderSystem =
        IRSystem::createFrameSystem("EditorHelpRender", [&editor, lastHint = ""]() mutable {
            const bool blocked = editor.helpGuard_.blocked();
            editor.shortcutHints_.draw(
                IREntity::getComponent<C_TriangleCanvasTextures>(IRRender::getCanvas("gui")),
                blocked || documentInteractionBlocked(editor)
            );
            const char *hint = blocked ? ""
                               : editor.shortcutHints_.lastBadgeCount() > 0
                                   ? kShortcutBadgeHelp
                                   : kWorkspaceGuides[static_cast<int>(editor.workspace_)];
            if (hint != lastHint) {
                IRPrefab::HoverHelp::setIdleHint(hint);
                lastHint = hint;
            }
        });
    return {dockRenderSystem, helpRenderSystem};
}

InputControllerSystems createInputControllerSystems(EditorState &editor) {
    // Palette swatch poller: detect which swatch fired this frame,
    // update the active index, and mirror the selection bit onto every
    // swatch so the render system can highlight the active one. Runs
    // in INPUT, AFTER WIDGET_INPUT so `fireAction_` is already set for
    // this frame's clicks.
    auto paletteUpdateSystem = IRSystem::createFrameSystem("EditorPaletteUpdate", [&editor]() {
        if (!IRVoxelEditor::authoringInteractionBlocked(editor))
            editor.paletteUi_.update(editor.palette_, editor.activeSwatchIdx_);
    });

    // Bone-paint selector. Clicking a swatch sets activeBoneIdx_
    // and reconciles the selected-bit so the renderer highlights the active bone.
    auto bonePaintUpdateSystem = IRSystem::createFrameSystem("EditorBonePaintUpdate", [&editor]() {
        updateSwatchSelection(editor.bonePaint_.boneSwatches_, editor.bonePaint_.activeBoneIdx_);
    });
    return {paletteUpdateSystem, bonePaintUpdateSystem};
}

ViewportControllerSystems createViewportControllerSystems(EditorState &editor) {
    auto rotState = std::make_shared<RotateParams>();
    rotState->focusOptions_.resolveSurface_ = [&editor](IREntity::EntityId id) {
        return IRVoxelEditor::resolveOrbitFocus(editor, id);
    };
    const auto scrollSystem =
        IRSystem::createFrameSystem("EditorViewportScroll", [rotState, &editor]() {
            IRVoxelEditor::updateViewportScroll(editor, *rotState);
        });
    auto rotateSystem = IRSystem::createFrameSystem("EditorViewportRotate", [rotState, &editor]() {
        if (editor.lodPreview_.active()) {
            rotState->anchor_.end();
            rotState->dragging_ = false;
            return;
        }
        if (IRRender::isSpatialViewEnabled()) {
            const auto pressed = [](IRInput::KeyMouseButtons button) {
                return IRInput::checkKeyMouseButton(button, IRInput::PRESSED);
            };
            const bool alt = IRInput::checkKeyMouseModifiers(IRInput::kModifierAlt);
            const bool control = IRInput::checkKeyMouseModifiers(IRInput::kModifierControl);
            const bool cursorOrbit = (alt && pressed(IRInput::kMouseButtonLeft)) ||
                                     (control && pressed(IRInput::kMouseButtonMiddle));
            if (!rotState->dragging_ && (pressed(IRInput::kMouseButtonRight) || cursorOrbit) &&
                IRVoxelEditor::canStartEditorCameraGesture(editor)) {
                rotState->dragging_ = true;
                rotState->dragButton_ =
                    pressed(IRInput::kMouseButtonRight)  ? IRInput::kMouseButtonRight
                    : pressed(IRInput::kMouseButtonLeft) ? IRInput::kMouseButtonLeft
                                                         : IRInput::kMouseButtonMiddle;
                rotState->startMouse_ = IRInput::getMousePosition();
                rotState->startOrbit_ = IRPrefab::Camera::getOrbitAngles();
                if (cursorOrbit)
                    rotState->anchor_.begin(true, rotState->focusOptions_);
                else {
                    const auto center = IRVoxelEditor::editorPlaneCenter(editor);
                    rotState->anchor_
                        .beginAt(center, IRRender::worldPos3DToWindowPointsExact(center), true);
                }
            }
            if (rotState->dragging_) {
                const bool rolling = rotState->dragButton_ == IRInput::kMouseButtonLeft &&
                                     IRInput::checkKeyMouseModifiers(IRInput::kModifierShift);
                const auto delta = (IRInput::getMousePosition() - rotState->startMouse_) *
                                   editor.navigation_.dragSensitivity_;
                const auto start = rotState->startOrbit_;
                IRPrefab::Camera::setOrbitAngles(
                    start.azimuth_ + (rolling ? 0.0f : delta.x),
                    start.elevation_ + (rolling ? 0.0f : delta.y),
                    start.roll_ + (rolling ? delta.x : 0.0f)
                );
                rotState->startMouse_ = IRInput::getMousePosition();
                rotState->startOrbit_ = IRPrefab::Camera::getOrbitAngles();
                rotState->anchor_.updateIndicator();
                if (IRInput::checkKeyMouseButton(rotState->dragButton_, IRInput::RELEASED) ||
                    (!pressed(rotState->dragButton_) &&
                     !IRInput::checkKeyMouseButton(rotState->dragButton_, IRInput::HELD))) {
                    rotState->anchor_.end();
                    rotState->dragging_ = false;
                }
            }
            return;
        }
        bool rightPressed =
            IRInput::checkKeyMouseButton(IRInput::kMouseButtonRight, IRInput::PRESSED);
        bool rightHeld = IRInput::checkKeyMouseButton(IRInput::kMouseButtonRight, IRInput::HELD);
        bool rightReleased =
            IRInput::checkKeyMouseButton(IRInput::kMouseButtonRight, IRInput::RELEASED);

        if (rightPressed && !rotState->dragging_ &&
            IRVoxelEditor::canStartEditorCameraGesture(editor)) {
            rotState->dragging_ = true;
            rotState->startMouseX_ = IRInput::getMousePositionScreen().x;
            rotState->startYaw_ = IRPrefab::Camera::getYaw();
            rotState->anchor_.begin(
                IRInput::checkKeyMouseModifiers(IRInput::kModifierShift) !=
                    IRPrefab::Camera::cursorPivotByDefault(),
                rotState->focusOptions_
            );
        }

        if (rotState->dragging_ && rightHeld) {
            const float deltaX = IRInput::getMousePositionScreen().x - rotState->startMouseX_;
            IRPrefab::Camera::setYaw(
                rotState->startYaw_ + deltaX * IRVoxelEditor::kRotationSensitivity
            );
            rotState->anchor_.updateIndicator();
        }
        if (rotState->dragging_ && (rightReleased || (!rightPressed && !rightHeld))) {
            rotState->anchor_.end();
            rotState->dragging_ = false;
        }
    });
    IRPrefab::CursorPivot::installOrbitAnchorPreDestroyHook(
        rotState,
        [](const auto &owner) -> IRPrefab::CursorPivot::OrbitAnchor & { return owner->anchor_; },
        [](const auto &owner) {
            owner->dragging_ = false;
            owner->scrollOrbit_ = false;
        }
    );
    return {rotState, scrollSystem, rotateSystem};
}

HelpControllerSystems createHelpControllerSystems(EditorState &editor) {
    const auto helpPrepareSystem = IRSystem::createFrameSystem("EditorHelpPrepare", [&editor]() {
        const bool helpOpened = editor.helpGuard_.prepare(editor.widgetHideReasons_);
        const bool actionsOpened = editor.actionsGuard_.prepare(editor.widgetHideReasons_);
        if (helpOpened || actionsOpened) {
            IRVoxelEditor::settleDocumentEdits(editor);
            IRVoxelEditor::setTransformMode(editor, false);
        }
    });
    const auto helpCaptureSystem = IRSystem::createFrameSystem("EditorHelpCapture", [&editor]() {
        editor.helpGuard_.capture();
        editor.actionsGuard_.capture(editor.widgetHideReasons_);
    });
    return {helpPrepareSystem, helpCaptureSystem};
}

} // namespace IRVoxelEditor
