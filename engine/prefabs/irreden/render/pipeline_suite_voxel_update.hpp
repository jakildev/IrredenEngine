#ifndef PIPELINE_SUITE_VOXEL_UPDATE_H
#define PIPELINE_SUITE_VOXEL_UPDATE_H

// `IRPrefab::Pipeline::voxelUpdate()`: the UPDATE voxel chain from
// `kVoxelUpdate`.

#include <irreden/render/pipeline_suite_create.hpp>

#include <irreden/render/systems/system_lod_update.hpp>
#include <irreden/update/systems/system_propagate_transform.hpp>
#include <irreden/voxel/systems/system_rebuild_grid_voxels.hpp>
#include <irreden/voxel/systems/system_update_voxel_set_children.hpp>

#include <list>

namespace IRPrefab::Pipeline {

/// Creates `kVoxelUpdate`'s stages that @p options selects (by default
/// `LOD_UPDATE`, `PROPAGATE_TRANSFORM`, `UPDATE_VOXEL_SET_CHILDREN`,
/// `REBUILD_GRID_VOXELS`, `REBUILD_GRID_VOXELS_IMPLICIT`) in table order and
/// returns them in that order. Each stage is created here.
inline std::list<IRSystem::SystemId> voxelUpdate(const StageOptions &options = {}) {
    return detail::createSuite<kVoxelUpdate>(options);
}

} // namespace IRPrefab::Pipeline

#endif /* PIPELINE_SUITE_VOXEL_UPDATE_H */
