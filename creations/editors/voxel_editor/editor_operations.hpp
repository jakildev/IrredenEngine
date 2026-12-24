#ifndef EDITOR_OPERATIONS_H
#define EDITOR_OPERATIONS_H

#include "document_lifecycle.hpp"
#include "entity_scene.hpp"

#include <irreden/voxel/components/component_voxel_set.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

// Editor operations main.cpp defines over the state it owns, for the parts of
// the editor compiled apart from it.
namespace IRVoxelEditor {

bool documentInteractionBlocked();
bool authoringInteractionBlocked();
void setTransformMode(bool on);
void selectEditorPart(int index, bool createGizmos = true);
IRMath::ivec3 nextPartSize();
void resetEditorView();
void hideSculptGhost();
bool cursorOverEditorUi();
IRMath::vec3 editorPlaneCenter();
std::vector<IRMath::vec3> editorFocusPoints();
IRMath::ivec3 voxelSetCellOrigin(
    const IRComponents::C_VoxelSetNew &set, const IRComponents::C_WorldTransform &worldTransform
);
IRMath::vec3 voxelSetLocalToWorld(
    const IRComponents::C_VoxelSetNew &set,
    const IRComponents::C_WorldTransform &worldTransform,
    IRMath::vec3 local
);
std::optional<IRMath::vec3> voxelSetWorldToLocal(
    const IRComponents::C_VoxelSetNew &set,
    const IRComponents::C_WorldTransform &worldTransform,
    IRMath::vec3 world
);

void applyEditRaw(
    IREntity::EntityId voxelSetEntity,
    IRComponents::C_VoxelSetNew &set,
    IRMath::ivec3 localIdx,
    std::size_t flat,
    bool place,
    IRMath::Color placeColor,
    std::uint8_t boneId,
    bool paintOnly = false
);
void applyEdit(
    IREntity::EntityId voxelSetEntity,
    IRComponents::C_VoxelSetNew &set,
    IRMath::ivec3 localIdx,
    std::size_t flat,
    bool place,
    IRMath::Color placeColor,
    std::uint8_t boneId = 0,
    bool paintOnly = false
);

// How a binding change reaches the RECIPES sliders. IF_SHOWN writes them only
// while they already describe the bound recipe; REPOINT first points the list
// and the sliders at it.
enum class RecipeSliderSync { NONE, IF_SHOWN, REPOINT };

struct RecipeBindingChange {
    std::string partId_;
    std::optional<PartRecipeBinding> before_;
    std::optional<PartRecipeBinding> after_;
    RecipeSliderSync sliderSync_ = RecipeSliderSync::NONE;
};

void commitStroke(
    bool derivedStateAlreadySynced = false,
    std::optional<RecipeBindingChange> bindingChange = std::nullopt
);

// The fill-mode status label's current text, "" until the label is built.
std::string fillModeLabelText();

void markDocumentEdited();
void requestDocumentAction(DocumentAction action, DocumentLocation target = {});
void beginDocumentSave(bool saveAs);
void clearUndoHistory();
void replayDocumentUndo(bool redo);

void selectWorkspace(std::size_t i);
void activateSculptButton(std::size_t i);
void focusEditorWorkarea();
void finishSculptStroke();
void cancelSculptStroke();
bool localToolUnsupported(const char *tool);
bool applyLoft(IRMath::Color color);
void seatEditorMirrorAxis(int axis);

bool canEditAnimationFrames();
void addAnimationFrame();
void duplicateAnimationFrame();
void switchToFrame(int frameIndex);
void snapshotLiveToFrame(int idx);
void loadFrameToLive(int idx);

void logLayerState();
void applyLayerVisibility(std::uint8_t layerId, bool visible);

IREntity::EntityId ensureRigRoot();
IREntity::EntityId addJointAuthored();
void resetJointChain();
void setCurrentPoseAsBind();

void toggleLocalPartEdit();
void closeLocalPartEdit();
void finishPartEdits();
bool cancelPartEdits();
void updatePartTransformHistory();
void addEditorVoxelPart();
void addEditorShapePart();
void removeSelectedPart();
void selectRelativeEditorPart(int offset);
void cycleSelectedPartRotationMode();
void toggleModePreviewTwin();
void clearEntitySceneForLoad();
void stepLodTierPin(int delta);
void applyRadialArray(int count, float radius, float perCopyYaw);
void applyLinearArray(int count, IRMath::vec3 step);
void toggleRotationalSymmetry();

} // namespace IRVoxelEditor

#endif // EDITOR_OPERATIONS_H
