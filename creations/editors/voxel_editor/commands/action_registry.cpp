#include "commands.hpp"
#include "../document/document.hpp"
#include "../tools/tools.hpp"

#include "../editor_actions.hpp"
#include "../editor_operations.hpp"

#include <irreden/ir_command.hpp>
#include <irreden/render/actions_window.hpp>
#include <irreden/render/hover_help_state.hpp>
#include <irreden/render/widget_actions.hpp>
#include <irreden/render/widgets.hpp>

#include <functional>

namespace IRVoxelEditor {

static void registerEditorAction(
    EditorState &editor, const EditorActionRow &row, std::function<void()> body, int shortcut = 0
) {
    IRCommand::ActionSpec spec;
    spec.id_ = row.id_;
    spec.label_ = row.label_;
    spec.section_ = row.section_;
    spec.description_ = row.description_;
    if (shortcut)
        spec.defaultChords_ = {
            {static_cast<IRInput::KeyMouseButtons>(IRInput::kKeyButton0 + shortcut),
             IRInput::kModifierNone}
        };
    spec.available_ = [&editor, id = std::string(row.id_)]() {
        return !documentInteractionBlocked(editor) && !editor.helpGuard_.blocked() &&
               !editor.motionPreview_.active() && !editor.lodPreview_.active() &&
               !editor.sculpt_.cameraInputBlocked_ &&
               (editor.actionsGuard_.invoking() || IRPrefab::ActionsWindow::isOpen() ||
                IRPrefab::Widget::actionWidget(id) != IREntity::kNullEntity);
    };
    spec.invoke_ = [&editor, id = std::string(row.id_), body = std::move(body)]() {
        ++editor.editorActionRuns_[id];
        body();
    };
    IRCommand::registerAction(std::move(spec));
}

void registerEditorActions(EditorState &editor) {
    IRCommand::actions().adoptNamedCommands("editor", adoptedCommandSection);
    static_assert(kSculptToolbarActions.size() == kSculptButtons.size());
    for (std::size_t i = 0; i < kSculptToolbarActions.size(); ++i)
        registerEditorAction(
            editor,
            kSculptToolbarActions[i],
            [&editor, i]() { activateSculptButton(editor, i); },
            kSculptButtons[i].shortcutNumber_
        );
    for (std::size_t i = 0; i < kWorkspaceActions.size(); ++i)
        registerEditorAction(editor, kWorkspaceActions[i], [&editor, i]() {
            selectWorkspace(editor, i);
        });
    registerEditorAction(editor, kLocalEditAction, [&editor]() { toggleLocalPartEdit(editor); });
    registerEditorAction(editor, kFocusAction, [&editor]() { focusEditorWorkarea(editor); });
    for (int axis = 0; axis < kPartSizeAxisCount; ++axis) {
        const auto index = static_cast<std::size_t>(axis);
        const auto revealField = [&editor, index]() {
            IRPrefab::ActionsWindow::setOpen(false);
            editor.actionsGuard_.prepare(editor.widgetHideReasons_);
            if (!IRPrefab::Widget::isVisible(editor.partDimensions_[index].widgets()[1]))
                selectWorkspace(editor, 0);
        };
        registerEditorAction(editor, kPartSizeFocusActions[index], [&editor, index, revealField]() {
            revealField();
            IRPrefab::Widget::focus(editor.partDimensions_[index].widgets()[1]);
        });
        registerEditorAction(
            editor,
            kPartSizeIncreaseActions[index],
            [&editor, index, revealField]() {
                revealField();
                const auto field = editor.partDimensions_[index].widgets()[1];
                IRPrefab::Widget::setNumberFieldValue(
                    field,
                    IRPrefab::Widget::numberFieldValue(field) + 1
                );
            }
        );
        registerEditorAction(
            editor,
            kPartSizeDecreaseActions[index],
            [&editor, index, revealField]() {
                revealField();
                const auto field = editor.partDimensions_[index].widgets()[1];
                IRPrefab::Widget::setNumberFieldValue(
                    field,
                    IRPrefab::Widget::numberFieldValue(field) - 1
                );
            }
        );
    }
    IRPrefab::ActionsWindow::registerToggleAction();
    if (const auto load = IRPrefab::ActionsWindow::attachUserKeymap("voxel_editor");
        load && load->status_ != IRCommand::KeymapLoadStatus::LOADED &&
        load->status_ != IRCommand::KeymapLoadStatus::MISSING) {
        IR_LOG_WARN("Keymap not applied: {}", load->message_);
    }
}

void bindEditorActionWidgets(EditorState &editor) {
    IRPrefab::Widget::bindAction(editor.shapesPanel_.eraseButton(), "editor.erase_mode");
    for (std::size_t i = 0; i < editor.sculpt_.buttons_.size(); ++i) {
        IRPrefab::Widget::bindAction(editor.sculpt_.buttons_[i], kSculptToolbarActions[i].id_);
        editor.shortcutHints_.add(editor.sculpt_.buttons_[i], kSculptToolbarActions[i].label_);
    }
    for (std::size_t i = 0; i < editor.workspaceButtons_.size() && i < kWorkspaceActions.size();
         ++i)
        IRPrefab::Widget::bindAction(editor.workspaceButtons_[i], kWorkspaceActions[i].id_);
    if (editor.localEditButton_ != IREntity::kNullEntity)
        IRPrefab::Widget::bindAction(editor.localEditButton_, kLocalEditAction.id_);
    if (editor.focusButton_ != IREntity::kNullEntity)
        IRPrefab::Widget::bindAction(editor.focusButton_, kFocusAction.id_);
    for (int axis = 0; axis < kPartSizeAxisCount; ++axis) {
        const auto index = static_cast<std::size_t>(axis);
        const auto widgets = editor.partDimensions_[index].widgets();
        const auto bind = [](IREntity::EntityId widget, const EditorActionRow &action) {
            IRPrefab::Widget::bindAction(widget, action.id_);
            // The panel's explicit help takes precedence over action fallback.
            IRPrefab::HoverHelp::set(widget, action.description_);
        };
        bind(widgets[0], kPartSizeDecreaseActions[index]);
        bind(widgets[1], kPartSizeFocusActions[index]);
        bind(widgets[2], kPartSizeIncreaseActions[index]);
    }
    for (const auto &[widget, id] : IRPrefab::Widget::actionWidgets())
        editor.shortcutHints_.add(widget, "");
}

} // namespace IRVoxelEditor
