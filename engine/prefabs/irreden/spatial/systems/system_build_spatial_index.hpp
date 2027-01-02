#ifndef SYSTEM_BUILD_SPATIAL_INDEX_H
#define SYSTEM_BUILD_SPATIAL_INDEX_H

#include <irreden/ir_entity.hpp>
#include <irreden/ir_system.hpp>

#include <irreden/entity/components/component_world_transform.hpp>
#include <irreden/spatial/components/component_spatial_index.hpp>

#include <cstddef>

namespace IRSystem {

// Rebuilds the C_SpatialIndex singleton each frame from the world positions
// of every C_WorldTransform entity carrying the C_SpatialQueryable opt-in
// tag. A creation registers this in its UPDATE pipeline AFTER
// PROPAGATE_TRANSFORM (so translation_ is the final world position) and
// BEFORE any system / Lua tick that calls IRPrefab::Spatial::queryRadius.
//
// The system writes the singleton (not an archetype column), so keep it in
// its own pipeline group — it cannot co-execute with anything else that
// touches C_SpatialIndex.
template <> struct System<BUILD_SPATIAL_INDEX> {
    // Refreshed at the start of every frame in beginTick() — stale value from
    // the prior frame is always overwritten before use.
    IRComponents::C_SpatialIndex *index_ = nullptr;

    void beginTick() {
        index_ = &IREntity::singleton<IRComponents::C_SpatialIndex>();
        index_->grid_.clear();
        std::size_t rowCount = 0;
        for (const IREntity::ArchetypeNode *node : IREntity::queryArchetypeNodesSimple(
                 IREntity::getArchetype<
                     IRComponents::C_WorldTransform,
                     IRComponents::C_SpatialQueryable>()
             )) {
            rowCount += static_cast<std::size_t>(node->length_);
        }
        index_->grid_.reserve(rowCount);
    }

    void tick(
        IREntity::EntityId entity,
        const IRComponents::C_WorldTransform &transform,
        const IRComponents::C_SpatialQueryable &
    ) {
        index_->grid_.insert(entity, transform.translation_);
    }

    static SystemId create() {
        return registerSystem<
            BUILD_SPATIAL_INDEX,
            const IRComponents::C_WorldTransform,
            IRComponents::C_SpatialQueryable>("BuildSpatialIndex");
    }
};

} // namespace IRSystem

#endif /* SYSTEM_BUILD_SPATIAL_INDEX_H */
