#include <irreden/render/entities/entity_voxel_pool_canvas.hpp>
#include <irreden/render/render_manager.hpp>
#include <irreden/voxel/voxel_pool_api.hpp>

// engine/render may not name the voxel-pool prefab, so every `RenderManager`
// member that builds or reads a pool is defined here, one layer above it.

namespace IRRender {

RenderManager::RenderManager(ivec2 gameResolution, FitMode fitMode)
    : RenderManager(
          gameResolution,
          &IREntity::Prefab<IREntity::PrefabTypes::kVoxelPoolCanvas>::create,
          fitMode
      ) {}

VoxelPoolAllocation RenderManager::allocateVoxels(unsigned int size, std::string canvasName) {
    return IRPrefab::VoxelPool::allocate(size, canvasName);
}

void RenderManager::deallocateVoxels(size_t startIndex, size_t size, std::string canvasName) {
    IRPrefab::VoxelPool::deallocate(startIndex, size, canvasName);
}

void RenderManager::markVoxelPoolRangeActive(
    size_t startIndex, size_t count, std::string canvasName
) {
    IRPrefab::VoxelPool::markRangeActive(startIndex, count, canvasName);
}

void RenderManager::markVoxelPoolRangeInactive(
    size_t startIndex, size_t count, std::string canvasName
) {
    IRPrefab::VoxelPool::markRangeInactive(startIndex, count, canvasName);
}

void RenderManager::markVoxelPoolVoxelActive(
    size_t voxelIndex, bool active, std::string canvasName
) {
    IRPrefab::VoxelPool::markVoxelActive(0, voxelIndex, active, canvasName);
}

void RenderManager::resyncVoxelPoolRangeFromColors(
    size_t startIndex, size_t count, std::string canvasName
) {
    IRPrefab::VoxelPool::resyncRangeFromColors(startIndex, count, canvasName);
}

} // namespace IRRender
