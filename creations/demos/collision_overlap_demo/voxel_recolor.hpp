#ifndef COLLISION_OVERLAP_DEMO_VOXEL_RECOLOR_H
#define COLLISION_OVERLAP_DEMO_VOXEL_RECOLOR_H

#include <irreden/ir_math.hpp>

#include <irreden/voxel/components/component_voxel_set.hpp>
#include <irreden/voxel/voxel_pool_api.hpp>

#include <cstddef>

namespace CollisionDemo {

// Gives every occupied voxel of a set one opaque colour. Transparent cells stay
// empty, so the set's bounds and active mask hold and only its GPU records are
// refreshed: marking cull bounds dirty would rebuild the pool-wide bounds.
inline void recolorOccupied(IRComponents::C_VoxelSetNew &voxelSet, IRMath::Color color) {
    IR_ASSERT(color.alpha_ != 0, "recolorOccupied: a transparent colour would change occupancy");
    for (int i = 0; i < voxelSet.numVoxels_; ++i) {
        if (voxelSet.voxels()[i].color_.alpha_ == 0) {
            continue;
        }
        voxelSet.voxels()[i].color_ = color;
        voxelSet.mirrorToRotationSource(i);
    }
    IRPrefab::VoxelPool::withPoolByEntity(
        voxelSet.canvasEntity_,
        [&](IRComponents::C_VoxelPool &pool) {
            pool.markRecordsChanged(
                voxelSet.voxelStartIdx_,
                static_cast<std::size_t>(voxelSet.numVoxels_)
            );
        }
    );
}

} // namespace CollisionDemo

#endif /* COLLISION_OVERLAP_DEMO_VOXEL_RECOLOR_H */
