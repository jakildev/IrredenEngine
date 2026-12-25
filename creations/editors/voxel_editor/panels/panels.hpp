#ifndef EDITOR_PANELS_H
#define EDITOR_PANELS_H

#include "../editor_operations.hpp"
#include "../editor_state.hpp"

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace IRVoxelEditor {

// Destroys the live widgets of a prev/next pager and nulls their ids.
void destroyWidgetPager(
    IREntity::EntityId &previous, IREntity::EntityId &next, IREntity::EntityId &label
);

// Builds the RECIPES panel and docks one panel per IREditor.registerPanel
// below it. A no-op without --module; false when a panel's build function
// raises, which fails the launch the same way a module load error does.
bool initModuleUi(EditorState &editor);
// Builds the COMPONENTS panel when there is anything to attach.
void initComponentsUi(EditorState &editor);

// The frame systems keep a reference to `editor`, so it must outlive them.
//
// Drives both RECIPES and COMPONENTS. Runs after WIDGET_APPLY_LIST /
// WIDGET_APPLY_SLIDER / WIDGET_APPLY_TEXT_INPUT so this frame's selection and
// values are committed.
IRSystem::SystemId createRecipesSystem(EditorState &editor);
// Runs after GIZMO_HOVER, whose hover flag starts a drag.
IRSystem::SystemId createRecipeHandleSystem(EditorState &editor);

void configureRecipeSliders(EditorState &editor, int recipeIndex);
void updateComponentsPanel(EditorState &editor);

const ModuleRecipe *
boundRecipe(const EditorState &editor, const EditorPart &part, std::size_t &index);
bool evaluateRecipeCells(
    EditorState &editor,
    std::size_t recipeIndex,
    const std::vector<float> &values,
    const std::vector<RecipeClassMaskEntry> &mask,
    const IRComponents::C_VoxelSetNew &set,
    std::vector<RecipeCell> &cells
);
void setPartBinding(
    EditorState &editor,
    const std::string &partId,
    const std::optional<PartRecipeBinding> &binding,
    RecipeSliderSync sync
);

const EditorPart *recipeHandlePart(const EditorState &editor);
void refreshRecipeHandles(EditorState &editor);
void endRecipeHandleDrag(EditorState &editor);
void destroyRecipeHandles(EditorState &editor);

bool classPaintAppliesTo(const EditorState &editor, IREntity::EntityId entity);
void paintSelectedRecipeClass(EditorState &editor, IRMath::ivec3 local);

} // namespace IRVoxelEditor

#endif // EDITOR_PANELS_H
