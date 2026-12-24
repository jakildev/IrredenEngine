#include <irreden/render/entities/entity_voxel_pool_canvas.hpp>
#include <irreden/render/render_manager.hpp>

namespace IRRender {

RenderManager::RenderManager(ivec2 gameResolution, FitMode fitMode)
    : RenderManager(
          gameResolution,
          &IREntity::Prefab<IREntity::PrefabTypes::kVoxelPoolCanvas>::create,
          fitMode
      ) {}

} // namespace IRRender
