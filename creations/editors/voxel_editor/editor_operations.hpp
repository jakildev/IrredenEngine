#ifndef EDITOR_OPERATIONS_H
#define EDITOR_OPERATIONS_H

#include "document_lifecycle.hpp"
#include "entity_scene.hpp"
#include "viewport.hpp"

#include <irreden/voxel/components/component_voxel_set.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace IRVoxelEditor {

struct EditorState;

bool documentInteractionBlocked(const EditorState &editor);
bool authoringInteractionBlocked(const EditorState &editor);
void setTransformMode(EditorState &editor, bool on);
void selectEditorPart(EditorState &editor, int index, bool createGizmos = true);
IRMath::ivec3 nextPartSize(const EditorState &editor);
// How a binding change reaches the RECIPES sliders. IF_SHOWN writes them only
// while they already describe the bound recipe; REPOINT first points the list
// and the sliders at it.
enum class RecipeSliderSync { NONE, IF_SHOWN, REPOINT };

// The fill-mode status label's current text, "" until the label is built.
std::string fillModeLabelText(const EditorState &editor);

void markDocumentEdited(EditorState &editor);
void clearUndoHistory(EditorState &editor);
void replayDocumentUndo(EditorState &editor, bool redo);

bool localToolUnsupported(EditorState &editor, const char *tool);
void seatEditorMirrorAxis(EditorState &editor, int axis);

bool canEditAnimationFrames(const EditorState &editor);
void addAnimationFrame(EditorState &editor);
void duplicateAnimationFrame(EditorState &editor);
void switchToFrame(EditorState &editor, int frameIndex);
void snapshotLiveToFrame(EditorState &editor, int idx);
void loadFrameToLive(const EditorState &editor, int idx);

void logLayerState(const EditorState &editor);
void applyLayerVisibility(const EditorState &editor, std::uint8_t layerId, bool visible);

IREntity::EntityId ensureRigRoot(EditorState &editor);
IREntity::EntityId addJointAuthored(EditorState &editor);
void resetJointChain(EditorState &editor);
void setCurrentPoseAsBind(EditorState &editor);

void toggleLocalPartEdit(EditorState &editor);
void closeLocalPartEdit(EditorState &editor);
void finishPartEdits();
bool cancelPartEdits();
void updatePartTransformHistory();
void addEditorVoxelPart(EditorState &editor);
void addEditorShapePart(EditorState &editor);
void removeSelectedPart(EditorState &editor);
void selectRelativeEditorPart(EditorState &editor, int offset);
void cycleSelectedPartRotationMode(EditorState &editor);
void toggleModePreviewTwin(EditorState &editor);
void clearEntitySceneForLoad(EditorState &editor);
void stepLodTierPin(EditorState &editor, int delta);
void applyRadialArray(EditorState &editor, int count, float radius, float perCopyYaw);
void applyLinearArray(EditorState &editor, int count, IRMath::vec3 step);
void toggleRotationalSymmetry(EditorState &editor);

} // namespace IRVoxelEditor

#endif // EDITOR_OPERATIONS_H
