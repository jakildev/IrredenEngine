#include "commands.hpp"
#include "../tools/tools.hpp"

#include "../editor_operations.hpp"

#include <irreden/ir_command.hpp>
#include <irreden/ir_window.hpp>
#include <irreden/common/undo.hpp>

#include <algorithm>

namespace IRVoxelEditor {

void registerSculptCommands(EditorState &editor) {
    // X/Y/Z: toggle mirror-symmetry axis. When an axis turns ON, seat its mirror
    // plane at the editable set's centre ((size-1)/2, pairing cell 0 with size-1)
    // so the edit reflection (applyEdit → applyMirrors) lands within [0, size); the
    // default offset 0 would map cell v to -v, out of bounds, dropping every
    // mirror. There is no UI for a non-centre plane, so the centre is the only
    // meaningful position; leaving the offset alone on toggle-OFF keeps a
    // symmetry-disabled scene's saved META (sym_offset_*) untouched.
    auto logSymmetry = [&editor]() {
        IR_LOG_INFO(
            "Symmetry: X={} Y={} Z={}",
            editor.symmetry_.enableX_ ? "ON" : "OFF",
            editor.symmetry_.enableY_ ? "ON" : "OFF",
            editor.symmetry_.enableZ_ ? "ON" : "OFF"
        );
    };
    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonX,
        [&editor, logSymmetry]() {
            markDocumentEdited(editor);
            editor.symmetry_.enableX_ = !editor.symmetry_.enableX_;
            if (editor.symmetry_.enableX_)
                seatEditorMirrorAxis(editor, 0);
            logSymmetry();
        },
        IRInput::kModifierNone,
        IRInput::kModifierNone,
        "MIRROR X",
        "TOGGLE X-AXIS MIRROR SYMMETRY"
    );
    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonY,
        [&editor, logSymmetry]() {
            markDocumentEdited(editor);
            editor.symmetry_.enableY_ = !editor.symmetry_.enableY_;
            if (editor.symmetry_.enableY_)
                seatEditorMirrorAxis(editor, 1);
            logSymmetry();
        },
        IRInput::kModifierNone,
        IRInput::kModifierControl,
        "MIRROR Y",
        "TOGGLE Y-AXIS MIRROR SYMMETRY"
    );
    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonZ,
        [&editor, logSymmetry]() {
            markDocumentEdited(editor);
            editor.symmetry_.enableZ_ = !editor.symmetry_.enableZ_;
            if (editor.symmetry_.enableZ_)
                seatEditorMirrorAxis(editor, 2);
            logSymmetry();
        },
        IRInput::kModifierNone,
        IRInput::kModifierControl,
        "MIRROR Z",
        "TOGGLE Z-AXIS MIRROR SYMMETRY"
    );

    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonR,
        [&editor]() { applyRadialArray(editor, 6, 4.0f, 0.0f); },
        IRInput::kModifierControl,
        IRInput::kModifierNone,
        "RADIAL ARRAY",
        "MAKE SIX RADIAL COPIES OF THE SELECTED PART"
    );
    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonL,
        [&editor]() { applyLinearArray(editor, 3, IRMath::vec3(2.0f, 0.0f, 0.0f)); },
        IRInput::kModifierControl,
        IRInput::kModifierNone,
        "LINEAR ARRAY",
        "MAKE THREE LINEAR COPIES OF THE SELECTED PART"
    );
    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonY,
        [&editor]() { toggleRotationalSymmetry(editor); },
        IRInput::kModifierControl | IRInput::kModifierAlt,
        IRInput::kModifierNone,
        "ROTATIONAL SYMMETRY",
        "TOGGLE N-WAY SYMMETRY FOR THE SELECTED ARRAY GROUP"
    );

    // V — toggle erase-fill mode: the left-click place / box /
    // line / face gestures ERASE instead of place while it is on. Right-click
    // single-voxel erase is unaffected.
    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonV,
        [&editor]() {
            finishSculptStroke(editor);
            editor.shapePlacement_.cancel();
            editor.eraseMode_ = !editor.eraseMode_;
            editor.shapesPanel_.setEraseMode(editor.eraseMode_);
            IR_LOG_INFO("Erase-fill mode: {}", editor.eraseMode_ ? "ON" : "OFF");
        },
        IRInput::kModifierNone,
        IRInput::kModifierNone,
        "ERASE MODE",
        "TOGGLE ERASE-FILL MODE"
    );

    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonU,
        [&editor]() {
            finishSculptStroke(editor);
            if (localToolUnsupported(editor, "Class painting"))
                return;
            editor.classPaintMode_ = !editor.classPaintMode_;
            IR_LOG_INFO("Class paint mode: {}", editor.classPaintMode_ ? "ON" : "OFF");
        },
        IRInput::kModifierNone,
        IRInput::kModifierNone,
        "CLASS PAINT",
        "TOGGLE RECIPE CLASS PAINT MODE"
    );

    // G — toggle transform mode: gizmo handles take clicks only while it is on.
    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonG,
        [&editor]() {
            setTransformMode(editor, !editor.transformMode_);
            IR_LOG_INFO("Transform mode: {}", editor.transformMode_ ? "ON" : "OFF");
        },
        IRInput::kModifierNone,
        IRInput::kModifierNone,
        "TRANSFORM MODE",
        "GIZMOS TAKE CLICKS (PART MOVE/TURN, JOINT PLACE, FK POSE)"
    );
}

void registerFrameCommands(EditorState &editor) {
    // Frame-based animation controls. Keys not taken by the gizmo
    // controls (Q/E/Space/Z), symmetry (X/Y/Z), or the layer system
    // (K/[/]/H): Left/Right for frame nav, P play/pause, Shift+A add
    // blank frame, Shift+D duplicate, Backspace delete, L loop-mode toggle.

    // Left arrow — go to previous frame.
    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonLeft,
        [&editor]() { switchToFrame(editor, editor.anim_.activeFrame_ - 1); },
        IRInput::kModifierNone,
        IRInput::kModifierNone,
        "PREV FRAME",
        "GO TO PREVIOUS ANIMATION FRAME"
    );

    // Right arrow — go to next frame.
    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonRight,
        [&editor]() { switchToFrame(editor, editor.anim_.activeFrame_ + 1); },
        IRInput::kModifierNone,
        IRInput::kModifierNone,
        "NEXT FRAME",
        "GO TO NEXT ANIMATION FRAME"
    );

    // P — toggle play / pause; reset the elapsed timer and forward
    // direction so resuming always starts cleanly.
    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonP,
        [&editor]() {
            if (!canEditAnimationFrames(editor))
                return;
            auto &anim = editor.anim_;
            anim.playing_ = !anim.playing_;
            anim.elapsed_ = 0.0f;
            if (anim.playing_)
                anim.playDirection_ = 1;
            IR_LOG_INFO(
                "Playback: {}  ({} frames at {:.0f} FPS)",
                anim.playing_ ? "PLAYING" : "PAUSED",
                anim.frameCount(),
                anim.fps_
            );
        },
        IRInput::kModifierNone,
        IRInput::kModifierControl,
        "PLAY/PAUSE",
        "TOGGLE FRAME PLAYBACK"
    );

    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonA,
        [&editor]() { addAnimationFrame(editor); },
        IRInput::kModifierShift,
        IRInput::kModifierControl | IRInput::kModifierAlt,
        "ADD FRAME",
        "ADD BLANK FRAME (SINGLE VOXEL ASSET)"
    );

    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonD,
        [&editor]() { duplicateAnimationFrame(editor); },
        IRInput::kModifierShift,
        IRInput::kModifierControl | IRInput::kModifierAlt,
        "DUPLICATE FRAME",
        "DUPLICATE FRAME (SINGLE VOXEL ASSET)"
    );

    // Backspace — delete the current frame (minimum 1 frame). The deleted
    // frame's history context is discarded and the surviving frame's context
    // becomes active.
    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonBackspace,
        [&editor]() {
            if (!canEditAnimationFrames(editor))
                return;
            auto &anim = editor.anim_;
            if (anim.frameCount() <= 1) {
                IR_LOG_INFO("Cannot delete the only frame.");
                return;
            }
            const int deletedFrame = anim.activeFrame_;
            auto &contexts = editor.frameUndoContexts_;
            if (deletedFrame < static_cast<int>(contexts.size())) {
                markDocumentEdited(editor);
                IRPrefab::Undo::eraseContext(contexts[deletedFrame]);
                contexts.erase(contexts.begin() + deletedFrame);
            }
            anim.deleteCurrentFrame();
            if (anim.activeFrame_ < static_cast<int>(contexts.size())) {
                IRPrefab::Undo::selectContext(contexts[anim.activeFrame_]);
            }
            loadFrameToLive(editor, anim.activeFrame_);
            IR_LOG_INFO("Deleted frame (now {} / {})", anim.activeFrame_ + 1, anim.frameCount());
        },
        IRInput::kModifierNone,
        IRInput::kModifierControl,
        "DELETE FRAME",
        "DELETE THE CURRENT FRAME"
    );

    // L — toggle loop mode between LOOP and PING-PONG.
    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonL,
        [&editor]() {
            if (!canEditAnimationFrames(editor))
                return;
            auto &anim = editor.anim_;
            markDocumentEdited(editor);
            anim.loopMode_ =
                (anim.loopMode_ == LoopMode::LOOP) ? LoopMode::PING_PONG : LoopMode::LOOP;
            IR_LOG_INFO("Loop mode: {}", anim.loopMode_ == LoopMode::LOOP ? "LOOP" : "PING-PONG");
        },
        IRInput::kModifierNone,
        IRInput::kModifierControl,
        "LOOP MODE",
        "TOGGLE LOOP / PING-PONG PLAYBACK"
    );
}

void registerModeCommands(EditorState &editor) {
    // Escape: cancel drag if active, otherwise close the window.
    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonEscape,
        [&editor]() {
            if (editor.docks_.cancelDrag())
                return;
            if (editor.shapesPanel_.visible()) {
                const bool sizing = editor.shapePlacement_.phase() != ShapePlacementPhase::HOVER;
                editor.shapePlacement_.cancel();
                if (!sizing)
                    editor.shapesPanel_.setVisible(false);
                else
                    editor.shapesPanel_.showStatus("Cancelled / drag a new footprint");
                return;
            }
            if (cancelPartEdits())
                return;
            if (editor.sculpt_.dragging_) {
                cancelSculptStroke(editor);
                return;
            }
            if (editor.fillTool_.dragging_) {
                editor.fillTool_.dragging_ = false;
                hideSculptGhost(editor);
                IR_LOG_INFO("Fill drag cancelled (Escape).");
                return;
            }
            if (editor.localEdit_.active()) {
                closeLocalPartEdit(editor);
                return;
            }
            IRWindow::closeWindow();
        },
        IRInput::kModifierNone,
        IRInput::kModifierNone,
        "CANCEL / QUIT",
        "CANCEL DRAG OR CLOSE WINDOW"
    );

    // F — toggle loft mode on/off. Cancels any active fill drag and hides
    // the ghost shape so it doesn't linger over the mask panels.
    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonF,
        [&editor]() {
            finishSculptStroke(editor);
            if (localToolUnsupported(editor, "Loft"))
                return;
            auto &loft = editor.loftTool_;
            loft.active_ = !loft.active_;
            editor.fillTool_.dragging_ = false;
            hideSculptGhost(editor);
            IR_LOG_INFO("Loft mode: {}", loft.active_ ? "ON" : "OFF");
        },
        IRInput::kModifierNone,
        IRInput::kModifierNone,
        "LOFT MODE",
        "TOGGLE LOFT MASK MODE"
    );

    // Enter — stamp the current loft masks into the scene using the active
    // palette color. Does nothing if loft mode is inactive or masks are empty.
    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonEnter,
        [&editor]() {
            if (!editor.loftTool_.active_)
                return;
            const IRMath::Color placeColor = editor.palette_.color(editor.activeSwatchIdx_);
            if (applyLoft(editor, placeColor))
                IR_LOG_INFO("Loft stamped.");
        },
        IRInput::kModifierNone,
        IRInput::kModifierNone,
        "STAMP LOFT",
        "STAMP LOFT MASKS INTO SCENE"
    );

    // C — clear both loft masks when in loft mode. No-op outside loft mode
    // so the key stays available for future bindings.
    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonC,
        [&editor]() {
            if (!editor.loftTool_.active_)
                return;
            auto &loft = editor.loftTool_;
            std::fill(loft.maskXZ_.begin(), loft.maskXZ_.end(), false);
            std::fill(loft.maskYZ_.begin(), loft.maskYZ_.end(), false);
            IR_LOG_INFO("Loft masks cleared.");
        },
        IRInput::kModifierNone,
        IRInput::kModifierNone,
        "CLEAR LOFT",
        "CLEAR LOFT MASKS"
    );

    // K: add a new layer (auto-named from count, immediately becomes active).
    // N is reserved for frame-animation's "add blank frame" binding.
    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonK,
        [&editor]() {
            if (localToolUnsupported(editor, "Layers"))
                return;
            std::uint8_t id = editor.layerManager_.addLayer(
                "layer " + std::to_string(editor.layerManager_.layers().size())
            );
            if (id != 0) {
                markDocumentEdited(editor);
                editor.layerManager_.setActiveLayer(id);
            }
            IR_LOG_INFO("Layers after add:");
            logLayerState(editor);
        },
        IRInput::kModifierNone,
        IRInput::kModifierNone,
        "ADD LAYER",
        "ADD A NEW LAYER"
    );

    // [: select previous layer in display order (wraps around)
    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonLeftBracket,
        [&editor]() {
            if (localToolUnsupported(editor, "Layers"))
                return;
            markDocumentEdited(editor);
            editor.layerManager_.selectPrevLayer();
            logLayerState(editor);
        },
        IRInput::kModifierNone,
        IRInput::kModifierNone,
        "PREV LAYER",
        "SELECT PREVIOUS LAYER"
    );

    // ]: select next layer in display order (wraps around)
    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonRightBracket,
        [&editor]() {
            if (localToolUnsupported(editor, "Layers"))
                return;
            markDocumentEdited(editor);
            editor.layerManager_.selectNextLayer();
            logLayerState(editor);
        },
        IRInput::kModifierNone,
        IRInput::kModifierNone,
        "NEXT LAYER",
        "SELECT NEXT LAYER"
    );

    // J — toggle skeletal joint-authoring mode. While on, B adds a
    // joint and R starts a fresh chain off the rig root.
    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonJ,
        [&editor]() {
            if (localToolUnsupported(editor, "Joint authoring"))
                return;
            editor.jointTool_.active_ = !editor.jointTool_.active_;
            IR_LOG_INFO("Joint authoring: {}", editor.jointTool_.active_ ? "ON" : "OFF");
        },
        IRInput::kModifierNone,
        IRInput::kModifierNone,
        "JOINT MODE",
        "TOGGLE JOINT AUTHORING MODE"
    );

    // B — add a joint, chained to the active joint (or the rig root). No-op
    // outside joint mode so the key stays free for other tools.
    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonB,
        [&editor]() {
            if (!editor.jointTool_.active_)
                return;
            addJointAuthored(editor);
        },
        IRInput::kModifierNone,
        IRInput::kModifierNone,
        "ADD JOINT",
        "ADD JOINT TO ACTIVE CHAIN"
    );

    // R — start a new bone chain: the next B parents to the rig root rather
    // than the last-added joint. No-op outside joint mode.
    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonR,
        [&editor]() {
            if (!editor.jointTool_.active_)
                return;
            resetJointChain(editor);
        },
        IRInput::kModifierNone,
        IRInput::kModifierControl,
        "NEW CHAIN",
        "START A NEW BONE CHAIN"
    );

    // N — toggle bone-paint mode. While on, left-click writes
    // bone_id_ to the hit voxel and tints it with the selected bone's
    // display color. The bone selector swatch panel drives activeBoneIdx_.
    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonN,
        [&editor]() {
            finishSculptStroke(editor);
            editor.bonePaint_.active_ = !editor.bonePaint_.active_;
            IR_LOG_INFO(
                "Bone paint mode: {}  (active bone: {})",
                editor.bonePaint_.active_ ? "ON" : "OFF",
                editor.bonePaint_.activeBoneIdx_
            );
        },
        IRInput::kModifierNone,
        IRInput::kModifierNone,
        "BONE PAINT",
        "TOGGLE BONE PAINT MODE"
    );

    // T — set current pose as bind: the posed joint chain becomes
    // the new rest, skin matrices return to identity, and the rig's voxels
    // relax in place. No-op outside joint mode.
    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonT,
        [&editor]() {
            if (!editor.jointTool_.active_)
                return;
            setCurrentPoseAsBind(editor);
        },
        IRInput::kModifierNone,
        IRInput::kModifierNone,
        "SET BIND POSE",
        "SET CURRENT POSE AS BIND"
    );

    // H: toggle active layer visibility. Iterates C_VoxelSetNew and updates
    // voxel alpha so hidden layers vanish from the viewport immediately.
    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonH,
        [&editor]() {
            if (localToolUnsupported(editor, "Layers"))
                return;
            const std::uint8_t layerId = editor.layerManager_.activeLayerId();
            markDocumentEdited(editor);
            bool nowVisible = editor.layerManager_.toggleLayerVisibility(layerId);
            applyLayerVisibility(editor, layerId, nowVisible);
            IR_LOG_INFO("Layer {} visibility -> {}", layerId, nowVisible ? "shown" : "hidden");
        },
        IRInput::kModifierNone,
        IRInput::kModifierNone,
        "TOGGLE LAYER VIS",
        "TOGGLE ACTIVE LAYER VISIBILITY"
    );
}

} // namespace IRVoxelEditor
