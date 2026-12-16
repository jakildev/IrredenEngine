#ifndef SYSTEM_BUILD_COLLIDER_INDEX_H
#define SYSTEM_BUILD_COLLIDER_INDEX_H

#include <irreden/ir_profile.hpp>
#include <irreden/ir_system.hpp>

#include <irreden/system/components/component_static.hpp>
#include <irreden/update/collider_index.hpp>
#include <irreden/update/components/component_collider_iso3d_aabb.hpp>

#include <cstdint>
#include <vector>

namespace IRSystem {

// Builds the collider index once per update (IRPrefab::ColliderIndex::build).
// Slot: after PROPAGATE_TRANSFORM, before every collision consumer, in its
// own pipeline group; it runs on the main thread.
//
// The match is the build's own population, the colliders that are not
// settled, and excluding C_Settled makes the system a deriving one: no
// collider is promoted before a build has filed it from its final inputs.
// The work runs in beginTick, so the tick is empty.
//
// `rows_` and `pairs_` count one dispatch's work, read after it through
// getSystemParams (docs/design/collision-broad-phase.md, "The measurement
// slice"); a build tests no pairs.
template <> struct System<BUILD_COLLIDER_INDEX> {
    std::uint64_t rows_ = 0;
    std::uint64_t pairs_ = 0;

    void beginTick() {
        IR_PROFILE_FUNCTION(IR_PROFILER_COLOR_UPDATE);
        const IRPrefab::ColliderIndex::BuildCounts counts = IRPrefab::ColliderIndex::build();
        IR_ASSERT(
            counts.built_,
            "BUILD_COLLIDER_INDEX found the collider index already built this update: it is "
            "registered after a collision consumer. Register it right after PROPAGATE_TRANSFORM."
        );
        rows_ = counts.rows_;
        pairs_ = counts.pairs_;
    }

    void tick(
        const IREntity::Archetype &,
        std::vector<IREntity::EntityId> &,
        std::vector<IRComponents::C_ColliderIso3DAABB> &
    ) {}

    static SystemId create() {
        return registerSystem<
            BUILD_COLLIDER_INDEX,
            const IRComponents::C_ColliderIso3DAABB,
            Exclude<IRComponents::C_Settled>,
            MainThread>("BuildColliderIndex");
    }
};

} // namespace IRSystem

#endif /* SYSTEM_BUILD_COLLIDER_INDEX_H */
