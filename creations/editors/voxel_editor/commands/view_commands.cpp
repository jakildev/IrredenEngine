#include "commands.hpp"
#include "../document/document.hpp"
#include "../tools/tools.hpp"

#include "../editor_operations.hpp"

#include <irreden/ir_command.hpp>
#include <irreden/ir_platform.hpp>
#include <irreden/common/undo.hpp>
#include <irreden/render/camera_controls.hpp>
#include <irreden/render/help_overlay.hpp>
#include <irreden/render/perf_hud.hpp>

namespace IRVoxelEditor {

void registerHistoryCommands(EditorState &editor) {
    // The full camera suite minus Escape→CLOSE_WINDOW, which would conflict
    // with this editor's own drag-cancel handler. The S pan pair rides the
    // suite like every other axis: `CommandManager` decides a bare start/end
    // pair's eligibility once, at the press, so the Ctrl+S save chord shadows
    // both halves or neither, and no per-creation mask is needed.
    IRPrefab::Camera::registerStandardKeyboardCommands({.omit_ = {IRCommand::CLOSE_WINDOW}});
    IRPrefab::Undo::materialize();
    const auto historyCommand =
        [&editor](IRInput::KeyMouseButtons key, unsigned required, unsigned excluded, bool redo) {
            IRCommand::createCommand(
                IRInput::KEY_MOUSE,
                IRInput::PRESSED,
                key,
                [redo, &editor]() {
                    if (cancelPartEdits())
                        return;
                    finishSculptStroke(editor);
                    if (redo)
                        replayDocumentUndo(editor, true);
                    else
                        replayDocumentUndo(editor, false);
                },
                required,
                excluded,
                redo ? "REDO" : "UNDO",
                redo ? "REDO LAST EDIT" : "UNDO LAST EDIT"
            );
        };
    historyCommand(IRInput::kKeyButtonZ, IRInput::kModifierControl, IRInput::kModifierShift, false);
    historyCommand(
        IRInput::kKeyButtonY,
        IRInput::kModifierControl,
        IRInput::kModifierShift | IRInput::kModifierAlt,
        true
    );
    historyCommand(
        IRInput::kKeyButtonZ,
        IRInput::kModifierControl | IRInput::kModifierShift,
        0u,
        true
    );

    if constexpr (IRPlatform::kIsMacOS) {
        using namespace IRInput;
        const auto macShortcut = [](KeyMouseButtons key,
                                    bool shift,
                                    auto action,
                                    const char *name,
                                    const char *description) {
            const KeyModifierMask required = kModifierSuper | (shift ? kModifierShift : 0);
            IRCommand::createCommand(
                KEY_MOUSE,
                PRESSED,
                key,
                action,
                required,
                kModifierAll & ~required,
                name,
                description
            );
        };
        historyCommand(kKeyButtonZ, kModifierSuper, kModifierAll & ~kModifierSuper, false);
        historyCommand(
            kKeyButtonZ,
            kModifierSuper | kModifierShift,
            kModifierControl | kModifierAlt,
            true
        );
        macShortcut(
            kKeyButton0,
            false,
            [&editor] { resetEditorView(editor); },
            "RESET CAMERA",
            "RESET VIEW"
        );
        if (editor.documentsEnabled_) {
            macShortcut(
                kKeyButtonS,
                false,
                [&editor] { beginDocumentSave(editor, false); },
                "SAVE",
                "SAVE CURRENT DOCUMENT"
            );
            macShortcut(
                kKeyButtonS,
                true,
                [&editor] { beginDocumentSave(editor, true); },
                "SAVE AS",
                "SAVE AT THE NAME AND FOLDER IN THE DOCUMENT BAR"
            );
            macShortcut(
                kKeyButtonO,
                false,
                [&editor] {
                    requestDocumentAction(
                        editor,
                        DocumentAction::OPEN,
                        editor.documentPanel_.target()
                    );
                },
                "OPEN",
                "OPEN THE NAME AND FOLDER IN THE DOCUMENT BAR"
            );
            macShortcut(
                kKeyButtonN,
                false,
                [&editor] { requestDocumentAction(editor, DocumentAction::NEW_DOCUMENT); },
                "NEW",
                "START A NEW DOCUMENT"
            );
        }
    }
}

void registerViewCommands(EditorState &editor) {
    // F1 opens the registry-driven command help overlay. Every
    // named PRESSED binding registered below appears automatically.
    IRPrefab::HelpOverlay::registerToggleCommand();
    IRPrefab::HelpOverlay::registerToggleCommand(IRInput::kKeyButtonGraveAccent);
    // F3 shows the frame-rate HUD.
    IRPrefab::PerfHud::registerToggleCommand();

    IRCommand::createCommand(
        IRInput::KEY_MOUSE,
        IRInput::PRESSED,
        IRInput::kKeyButtonF12,
        []() { IRVideo::requestScreenshot(); },
        IRInput::kModifierNone,
        IRInput::kModifierNone,
        "SCREENSHOT",
        "SAVE SCREENSHOT TO SAVE_FILES/SCREENSHOTS"
    );

    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonQ,
        []() {
            if (IRRender::isSpatialViewEnabled()) {
                const auto orbit = IRPrefab::Camera::getOrbitAngles();
                IRPrefab::Camera::setOrbitAngles(
                    (IRMath::round(orbit.azimuth_ / IRMath::kHalfPi) - 1) * IRMath::kHalfPi,
                    orbit.elevation_,
                    orbit.roll_
                );
            } else {
                auto q =
                    static_cast<int>(IRMath::round(IRPrefab::Camera::getYaw() / IRMath::kHalfPi));
                IRPrefab::Camera::setYaw(static_cast<float>(q - 1) * IRMath::kHalfPi);
            }
        },
        IRInput::kModifierNone,
        IRInput::kModifierNone,
        "YAW CCW",
        "ROTATE CAMERA YAW 90 COUNTERCLOCKWISE"
    );

    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonE,
        []() {
            if (IRRender::isSpatialViewEnabled()) {
                const auto orbit = IRPrefab::Camera::getOrbitAngles();
                IRPrefab::Camera::setOrbitAngles(
                    (IRMath::round(orbit.azimuth_ / IRMath::kHalfPi) + 1) * IRMath::kHalfPi,
                    orbit.elevation_,
                    orbit.roll_
                );
            } else {
                auto q =
                    static_cast<int>(IRMath::round(IRPrefab::Camera::getYaw() / IRMath::kHalfPi));
                IRPrefab::Camera::setYaw(static_cast<float>(q + 1) * IRMath::kHalfPi);
            }
        },
        IRInput::kModifierNone,
        IRInput::kModifierNone,
        "YAW CW",
        "ROTATE CAMERA YAW 90 CLOCKWISE"
    );

    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonHome,
        [&editor] { resetEditorView(editor); },
        IRInput::kModifierNone,
        IRInput::kModifierNone,
        "RESET CAMERA",
        IRPlatform::kIsMacOS ? "RESET VIEW (HOME / FN+LEFT / CMD+0)" : "RESET VIEW"
    );
}

} // namespace IRVoxelEditor
