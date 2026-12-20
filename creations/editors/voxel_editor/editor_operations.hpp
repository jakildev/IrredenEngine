#ifndef EDITOR_OPERATIONS_H
#define EDITOR_OPERATIONS_H

#include "entity_scene.hpp"

#include <irreden/voxel/components/component_voxel_set.hpp>

#include <cstddef>
#include <string>
#include <vector>

// Editor operations main.cpp defines over the state it owns, for the parts of
// the editor compiled apart from it.
namespace IRVoxelEditor {

bool documentInteractionBlocked();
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

// The fill-mode status label's current text, "" until the label is built.
std::string fillModeLabelText();

const EditorPart *recipeHandlePart();
const ModuleRecipe *boundRecipe(const EditorPart &part, std::size_t &index);
bool evaluateRecipeCells(
    std::size_t recipeIndex,
    const std::vector<float> &values,
    const std::vector<RecipeClassMaskEntry> &mask,
    const IRComponents::C_VoxelSetNew &set,
    std::vector<RecipeCell> &cells
);

} // namespace IRVoxelEditor

#endif // EDITOR_OPERATIONS_H
