#ifndef EDITOR_PANELS_H
#define EDITOR_PANELS_H

#include "../editor_operations.hpp"
#include "../editor_state.hpp"
#include "../primitive_shapes.hpp"

#include <irreden/ir_platform.hpp>
#include <irreden/ir_engine.hpp>
#include <irreden/render/text_metrics.hpp>
#include <irreden/render/widget_text_layout.hpp>

#include <cstddef>
#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace IRVoxelEditor {

inline constexpr IRMath::ivec2 kHelpPanelPos{484, 112};
inline constexpr int kHelpPanelWidth = 506;
inline constexpr int kHelpTextInsetX = 8;
inline constexpr int kHelpTextSizePx = 16;
inline constexpr std::array kWorkspaceGuides{
    IRPlatform::kIsMacOS ? "Swipe: orbit / pinch: zoom. Option+drag: pivot; +Shift: roll. "
                           "Space+drag: pan. Cmd+0: reset. Backtick: keys."
                         : "Right drag to orbit. Scroll to zoom. Space + drag to pan.\n"
                           "Home resets the view. Hold Alt for shortcuts. F1 opens help.",
    "Select a part to set its parent or LOD range.\nPreview array copies before applying them.",
    "Choose a shape or recipe and adjust its settings.\nApply it to the selected part.",
    "Scrub frames or pose joints.\nUse Preview to play motion without editing.",
    "All tools are visible.\nChoose a workspace above to focus on one task."
};
inline constexpr const char *kShortcutBadgeHelp =
    IRPlatform::kIsMacOS ? "Release Option to use a key. Unlabeled controls have no shortcut yet."
                         : "Release Alt, then press the key shown above a control.";
inline constexpr std::array kWorkspaceLabels{
    "Sculpt", "Assemble", "Generate", "Animate", "All tools"
};
inline constexpr std::string_view kSelectedWorkspaceMark = ">";
inline constexpr IRMath::ivec2 kWorkspaceTabsPos{4, 31};
inline constexpr IRMath::ivec2 kResetViewButtonPos{964, 58};
inline constexpr int kToolbarGap = 4;
inline constexpr const char *kResetViewLabel = "Reset view";
inline constexpr const char *kResetLayoutLabel = "Reset layout";

IRPrefab::Text::TextSpec helpTextSpec();
int helpTextLines(const EditorState &editor, const IRPrefab::Text::TextSpec &text);
IRMath::ivec2 helpPanelSize(int titleBar, int lines, const IRPrefab::Text::TextSpec &text);
void fitToolbar(EditorState &editor, const IRPrefab::WidgetText::ThemeText &themeText);

IRPrefab::Prefab::PrefabShapeDescription selectedShapeDescription(const EditorState &editor);
bool spawnEditorShape(
    EditorState &editor,
    PrimitiveShape shape,
    IRMath::ivec3 size,
    std::optional<IRMath::vec3> placement = std::nullopt
);
void recomputeJointBindPose(EditorState &editor);
bool isRigJoint(const EditorState &editor, IREntity::EntityId entity);
bool hasRigForCompositeConversion(const EditorState &editor);
void disableJointAuthoringForLocalEdit(EditorState &editor);
void seedDemoSkeleton(EditorState &editor);

IRSystem::SystemId createScrubberSystem(EditorState &editor);
IRSystem::SystemId createAnimationPlaybackSystem(EditorState &editor);
IRSystem::SystemId createLodPanelSyncSystem(EditorState &editor);
IRSystem::SystemId createPartSizePanelSyncSystem(EditorState &editor);
IRSystem::SystemId createLayerSyncSystem(EditorState &editor);
IRSystem::SystemId createBakeSystem(EditorState &editor);
IRSystem::SystemId createArraySystem(EditorState &editor);
IRSystem::SystemId createPartTransformHistorySystem(EditorState &editor);
IRSystem::SystemId createJointBindSyncSystem(EditorState &editor, IRSystem::SystemId gizmoDragId);
IRSystem::SystemId createJointTreeSyncSystem(EditorState &editor);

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
