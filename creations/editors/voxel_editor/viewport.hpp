#ifndef IR_VOXEL_EDITOR_VIEWPORT_H
#define IR_VOXEL_EDITOR_VIEWPORT_H

#include "editor_core.hpp"

#include <irreden/entity/components/component_world_transform.hpp>
#include <irreden/voxel/components/component_voxel_set.hpp>

#include <cstddef>
#include <optional>

namespace IRVoxelEditor {

void resetEditorView(EditorState &editor);
std::optional<IRMath::vec3> resolveOrbitFocus(EditorState &editor, IREntity::EntityId entity);
void updateViewportScroll(EditorState &editor, RotateParams &state);
bool cursorOverEditorUi(EditorState &editor);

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
bool worldVoxelToLocal(
    const IRComponents::C_VoxelSetNew &set,
    const IRComponents::C_WorldTransform &worldTransform,
    IRMath::ivec3 worldVoxel,
    IRMath::ivec3 &outLocal,
    std::size_t &outFlat
);

} // namespace IRVoxelEditor

#endif // IR_VOXEL_EDITOR_VIEWPORT_H
