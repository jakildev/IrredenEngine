#ifndef EDITOR_COMMANDS_H
#define EDITOR_COMMANDS_H

#include "../editor_state.hpp"

namespace IRVoxelEditor {

// Bindings keep a reference to `editor`, so it must outlive the command
// manager. Registration order decides which binding wins a shared chord and the
// order of the help overlay: initCommands() calls these in declaration order.
void registerHistoryCommands(EditorState &editor);
void registerViewCommands(EditorState &editor);
void registerSculptCommands(EditorState &editor);
void registerFrameCommands(EditorState &editor);
void registerModeCommands(EditorState &editor);
void registerPartCommands(EditorState &editor);
void registerDocumentCommands(EditorState &editor);

// Adopts the commands registered above, then loads the user's keymap over them.
void registerEditorActions(EditorState &editor);
// Runs once the widgets exist.
void bindEditorActionWidgets(EditorState &editor);

} // namespace IRVoxelEditor

#endif // EDITOR_COMMANDS_H
