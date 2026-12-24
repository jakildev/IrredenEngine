#ifndef PIPELINE_SUITE_UNLIT_WORLD_H
#define PIPELINE_SUITE_UNLIT_WORLD_H

// `IRPrefab::Pipeline::unlitWorld()`: world geometry without lighting.

#include <irreden/render/pipeline_suite_create.hpp>

#include <irreden/render/systems/system_voxel_to_trixel.hpp>

#include <list>

namespace IRPrefab::Pipeline {

/// Creates the geometry stages selected from `kUnlitWorld`, in table order.
/// This suite never creates or attaches lighting.
inline std::list<IRSystem::SystemId> unlitWorld(const StageOptions &options = {}) {
    return detail::createSuite<kUnlitWorld>(options);
}

} // namespace IRPrefab::Pipeline

#endif /* PIPELINE_SUITE_UNLIT_WORLD_H */
