#ifndef IR_VOXEL_EDITOR_HELP_TEXT_WORKFLOW_H
#define IR_VOXEL_EDITOR_HELP_TEXT_WORKFLOW_H

#include "editor_actions.hpp"
#include "loft_panel.hpp"
#include "session_builder.hpp"
#include "workspace_controls_workflow.hpp"

#include <array>

// The editor's help text, scripted: one idle line per workspace, the gesture
// and loft rows of the F1 panel, a loft key moved mid-session, and the hover
// line of every array and palette control that carries its own fact.

namespace IRVoxelEditor::Session {

// Workspace tabs, by their row in `kWorkspaceActions`.
inline constexpr int kSculptTab = 0;
inline constexpr int kAssembleTab = 1;

// A control found by the label its help line opens with, or by its action.
struct HelpControl {
    const char *name_;
    int workspaceTab_;
    bool panel_ = false;
    const char *actionId_ = nullptr;
};
inline constexpr std::array kHelpControls{
    HelpControl{"Array", kAssembleTab, true},
    HelpControl{"Preview", kAssembleTab},
    HelpControl{"Apply", kAssembleTab},
    HelpControl{"Undo", kAssembleTab, false, "editor.toolbar.undo"},
    HelpControl{"Palette", kSculptTab, true},
    HelpControl{"Hex", kSculptTab},
    HelpControl{"Edit", kSculptTab},
    HelpControl{"Add", kSculptTab},
    HelpControl{"Palette file", kSculptTab},
    HelpControl{"Load", kSculptTab},
    HelpControl{"Save", kSculptTab},
    HelpControl{"Restore defaults", kSculptTab},
};

enum class HelpTextKind {
    GUIDE,         ///< the idle line of workspace `index_`
    GESTURE_ROWS,  ///< the F1 panel's pointer and view-reset rows
    LOFT_CAPTION,  ///< the drawn loft caption, which names no key
    MASK_PAINTED,  ///< the loft masks hold a cell
    MASK_CLEARED,  ///< the loft masks are empty
    LOFT_ROWS,     ///< the F1 panel's loft rows, Clear Loft on its new key
    CONTROL_HOVER, ///< the hover line of `kHelpControls[index_]`
};
struct HelpTextCheck {
    HelpTextKind kind_;
    int index_ = 0;
};

inline constexpr int kHelpTextRebindShot = static_cast<int>(kWorkspaceActions.size()) + 1;
inline constexpr IRInput::KeyMouseButtons kClearLoftKey = IRInput::kKeyButtonC;
inline constexpr IRInput::KeyMouseButtons kMovedClearLoftKey = IRInput::kKeyButtonF9;

// A GUI aim at `kHelpControls[index]`, resolved against the live widget.
constexpr IRMath::vec2 helpControlAim(int index) {
    return {-2.0f, static_cast<float>(index)};
}

bool evaluateHelpTextCheck(const void *context, std::string &actual);

inline Recipe buildHelpText(IRMath::ivec3 sceneSize) {
    using Type = IRVideo::GuiInputEvent::Type;
    constexpr IRMath::vec2 kScene{800, 650};
    Recipe recipe;
    recipe.name_ = "help_text";
    int frame = 0;
    const auto segment = [&](std::string label) {
        recipe.segments_.emplace_back().label_ = std::move(label);
        recipe.segments_.back().zoom_ = 8.0f;
        frame = 0;
    };
    const auto event = [&](Type type, IRInput::KeyMouseButtons button = IRInput::kNullButton) {
        recipe.segments_.back().events_.push_back(
            {.frameOffset_ = frame, .type_ = type, .button_ = button}
        );
        frame += 2;
    };
    const auto move = [&](IRMath::vec2 point) {
        Segment &current = recipe.segments_.back();
        current.guiAims_.push_back({static_cast<int>(current.events_.size()), point});
        event(Type::MOVE);
    };
    const auto tap = [&](IRInput::KeyMouseButtons button) {
        event(Type::PRESS, button);
        event(Type::RELEASE, button);
    };
    const auto click = [&](IRMath::vec2 point) {
        move(point);
        tap(IRInput::kMouseButtonLeft);
    };
    const auto openWorkspace = [&](int tab) { click(workspaceTabAim(tab)); };
    const auto expect = [&](HelpTextKind kind, const char *name, int index = 0) {
        const auto check = std::make_shared<HelpTextCheck>(HelpTextCheck{kind, index});
        recipe.checkStorage_.push_back(check);
        recipe.segments_.back().assertions_.push_back(
            IRPrefab::GuiTest::predicate(&evaluateHelpTextCheck, check.get(), name)
        );
    };

    constexpr std::array<const char *, kWorkspaceActions.size()> kGuideNames{
        "sculpt_guide",
        "assemble_guide",
        "generate_guide",
        "animate_guide",
        "all_tools_guide"
    };
    for (int i = 0; i < static_cast<int>(kGuideNames.size()); ++i) {
        segment(std::string("help_") + kGuideNames[i]);
        openWorkspace(i);
        move(kScene);
        expect(HelpTextKind::GUIDE, kGuideNames[i], i);
    }

    segment("help_gesture_rows");
    tap(IRInput::kKeyButtonF1);
    expect(HelpTextKind::GESTURE_ROWS, "f1_lists_the_gestures");

    // Clear Loft has moved by now: its old key must leave the painted cell.
    segment("help_loft_old_key");
    tap(IRInput::kKeyButtonF1);
    openWorkspace(kSculptTab);
    tap(IRInput::kKeyButtonF);
    click(loftCellCenterGuiTrixel(kLoftGridYZPos, {6, 1}, sceneSize.z));
    move(kScene);
    tap(kClearLoftKey);
    expect(HelpTextKind::LOFT_CAPTION, "loft_caption_names_no_key");
    expect(HelpTextKind::MASK_PAINTED, "old_key_leaves_the_mask");

    segment("help_loft_new_key");
    tap(kMovedClearLoftKey);
    expect(HelpTextKind::LOFT_CAPTION, "loft_caption_after_rebind");
    expect(HelpTextKind::MASK_CLEARED, "new_key_clears_the_mask");

    segment("help_loft_rows");
    tap(IRInput::kKeyButtonF1);
    expect(HelpTextKind::LOFT_ROWS, "f1_shows_the_new_loft_key");

    for (int i = 0; i < static_cast<int>(kHelpControls.size()); ++i) {
        const HelpControl &control = kHelpControls[i];
        segment("help_hover_" + std::to_string(i));
        if (i == 0) {
            tap(IRInput::kKeyButtonF1);
            tap(IRInput::kKeyButtonF);
            event(Type::PRESS, IRInput::kKeyButtonLeftControl);
            tap(IRInput::kKeyButtonP);
            event(Type::RELEASE, IRInput::kKeyButtonLeftControl);
        }
        openWorkspace(control.workspaceTab_);
        move(helpControlAim(i));
        expect(HelpTextKind::CONTROL_HOVER, control.name_, i);
    }
    return recipe;
}

} // namespace IRVoxelEditor::Session

#endif // IR_VOXEL_EDITOR_HELP_TEXT_WORKFLOW_H
