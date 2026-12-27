#ifndef EDITOR_TOOLS_H
#define EDITOR_TOOLS_H

#include "../editor_state.hpp"
#include "../editor_operations.hpp"

#include <irreden/ir_system.hpp>
#include <irreden/voxel/components/component_voxel_set.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

namespace IRVoxelEditor {

inline constexpr int kBoneSwatchCount = 8;
// Index 0 is neutral gray for unrigged voxels. Distinct hues at indices 1–7
// keep painted bone assignments distinguishable.
inline constexpr IRMath::Color kBoneColors[kBoneSwatchCount] = {
    IRMath::Color{180, 180, 180, 255},
    IRMath::Color{220, 80, 80, 255},
    IRMath::Color{80, 200, 80, 255},
    IRMath::Color{80, 120, 220, 255},
    IRMath::Color{220, 200, 60, 255},
    IRMath::Color{220, 120, 60, 255},
    IRMath::Color{200, 80, 220, 255},
    IRMath::Color{60, 200, 220, 255},
};
// Loft mask cell colors. Painted onto the GUI canvas by
// IRRender::drawMaskGridOntoCanvas in the EditorLoftRender system.
inline constexpr IRMath::Color kLoftCellOn{180, 220, 180, 230};
inline constexpr IRMath::Color kLoftCellOff{35, 38, 48, 220};

struct RecipeBindingChange {
    std::string partId_;
    std::optional<PartRecipeBinding> before_;
    std::optional<PartRecipeBinding> after_;
    RecipeSliderSync sliderSync_ = RecipeSliderSync::NONE;
};

struct SculptTarget {
    IRMath::ivec3 local_{};
    IRMath::ivec3 world_{};
    int axis_ = 2;
    float planeOffset_ = 0.0f;
    bool floor_ = false;
};

void applyEditRaw(
    EditorState &editor,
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
    EditorState &editor,
    IREntity::EntityId voxelSetEntity,
    IRComponents::C_VoxelSetNew &set,
    IRMath::ivec3 localIdx,
    std::size_t flat,
    bool place,
    IRMath::Color placeColor,
    std::uint8_t boneId = 0,
    bool paintOnly = false
);
void commitStroke(
    EditorState &editor,
    bool derivedStateAlreadySynced = false,
    std::optional<RecipeBindingChange> bindingChange = std::nullopt
);
void hideSculptGhost(EditorState &editor);
void cancelSculptStroke(EditorState &editor);
void finishSculptStroke(EditorState &editor);
int verticalVoxelDragDelta(IRMath::vec3 worldStart, IRMath::vec2 pointerDelta);
IRMath::ivec3 editTargetCell(const IRPrefab::Picking::RayHit &hit, bool erase, bool invert);
std::optional<SculptTarget>
sculptTarget(EditorState &editor, bool erase, bool paint, bool inverted);
void applyFillAABB(
    EditorState &editor,
    IREntity::EntityId entity,
    IRComponents::C_VoxelSetNew &set,
    const IRComponents::C_WorldTransform &gpos,
    IRMath::ivec3 worldA,
    IRMath::ivec3 worldB,
    bool place,
    IRMath::Color color,
    std::uint8_t boneId
);
void applyFillLine(
    EditorState &editor,
    IREntity::EntityId entity,
    IRComponents::C_VoxelSetNew &set,
    const IRComponents::C_WorldTransform &gpos,
    IRMath::ivec3 worldA,
    IRMath::ivec3 worldB,
    bool place,
    IRMath::Color color,
    std::uint8_t boneId
);
void applyFillFace(
    EditorState &editor,
    IREntity::EntityId entity,
    IRComponents::C_VoxelSetNew &set,
    const IRComponents::C_WorldTransform &gpos,
    IRMath::ivec3 worldHit,
    IRMath::ivec3 faceNormal,
    bool place,
    IRMath::Color color,
    std::uint8_t boneId
);
void updateGhostShape(
    EditorState &editor, IRMath::ivec3 worldA, IRMath::ivec3 worldB, bool lineMode
);
void refreshPendingSculptSets(EditorState &editor);
bool updateCameraGestureOwnership(EditorState &editor);
bool farSidePlacementHeld();
void fillOutlinedPlane(EditorState &editor, IRMath::Color color);
void applySculptCell(EditorState &editor, IRMath::ivec3 local);
void updateSculptBrush(
    EditorState &editor, bool blocked, IRMath::Color color, std::uint8_t bone, bool inverted
);
void updateShapePlacement(EditorState &editor, bool blocked);
void activateSculptButton(EditorState &editor, std::size_t i);
void updateSculptToolbar(EditorState &editor);
void updateHierarchyPanel(EditorState &editor);
bool applyLoft(EditorState &editor, IRMath::Color color);
void drawAuthoringPrimitives(EditorState &editor);
ConstructionPlane editorStampPlane(const EditorState &editor);
std::optional<ConstructionPlane> editorConstructionPlane(const EditorState &editor);

IRSystem::SystemId createLoftRenderSystem(EditorState &editor);
IRSystem::SystemId createLoftInputSystem(EditorState &editor);
IRSystem::SystemId createPlaceEraseSystem(EditorState &editor);

} // namespace IRVoxelEditor

#endif // EDITOR_TOOLS_H
