#ifndef COLLISION_OVERLAP_DEMO_TRANSFORM_STAGE_H
#define COLLISION_OVERLAP_DEMO_TRANSFORM_STAGE_H

#include <irreden/ir_system.hpp>

#include <irreden/render/pipeline_suite_voxel_update.hpp>

#include <list>

namespace CollisionDemo {

// The voxel UPDATE suite cut down to its transform stage. Collision reads world
// transforms, so a scene runs this stage ahead of it and the rest of the suite after.
inline std::list<IRSystem::SystemId> transformStage() {
    return IRPrefab::Pipeline::voxelUpdate(
        {.omit_ = {
             IRSystem::LOD_UPDATE,
             IRSystem::UPDATE_VOXEL_SET_CHILDREN,
             IRSystem::REBUILD_GRID_VOXELS,
             IRSystem::REBUILD_GRID_VOXELS_IMPLICIT,
         }}
    );
}

} // namespace CollisionDemo

#endif /* COLLISION_OVERLAP_DEMO_TRANSFORM_STAGE_H */
