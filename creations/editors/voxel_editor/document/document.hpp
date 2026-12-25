#ifndef EDITOR_DOCUMENT_H
#define EDITOR_DOCUMENT_H

#include "../editor_state.hpp"

#include <irreden/ir_system.hpp>

namespace IRVoxelEditor {

DocumentLocation legacyDocumentLocation();
inline constexpr unsigned workspaceMask(Workspace workspace) {
    return 1u << static_cast<unsigned>(workspace);
}
void settleDocumentEdits(EditorState &editor);
void requestDocumentAction(
    EditorState &editor, DocumentAction action, DocumentLocation target = {}
);
void beginDocumentSave(EditorState &editor, bool saveAs);
void appendEditorFocusBounds(IREntity::EntityId entity, std::vector<IRMath::vec3> &points);
IRMath::vec3 editorPlaneCenter(const EditorState &editor);
std::vector<IRMath::vec3> editorFocusPoints(const EditorState &editor);
void focusEditorWorkarea(EditorState &editor);
void stopMotionPreview(EditorState &editor);
void prepareLodCapture(EditorState &editor);
void selectWorkspace(EditorState &editor, std::size_t i);
void updateWorkspaces(EditorState &editor);

IRSystem::SystemId createDocumentSystem(EditorState &editor);
IRSystem::SystemId createMotionPreviewSystem(EditorState &editor);
IRSystem::SystemId createLodStableViewSystem(EditorState &editor);
IRSystem::SystemId createLodCaptureSystem(EditorState &editor);
IRSystem::SystemId createShadowProfileSystem(EditorState &editor);

} // namespace IRVoxelEditor

#endif // EDITOR_DOCUMENT_H
