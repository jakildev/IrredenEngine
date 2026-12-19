#ifndef COMPONENT_COLLIDER_INDEX_H
#define COMPONENT_COLLIDER_INDEX_H

#include <irreden/ir_entity.hpp>
#include <irreden/ir_job.hpp>
#include <irreden/spatial/collider_grid.hpp>

#include <irreden/entity/components/component_world_transform.hpp>
#include <irreden/update/components/component_collider_iso3d_aabb.hpp>
#include <irreden/update/components/component_collision_layer.hpp>

#include <cstdint>
#include <limits>
#include <vector>

namespace IRComponents {

struct C_ColliderMover;

// One archetype node of awake colliders, its columns resolved on the main
// thread for the workers that fill its records.
struct ColliderIndexMoverNode {
    IREntity::ArchetypeNode *node_;
    const std::vector<C_WorldTransform> *transforms_;
    const std::vector<C_ColliderIso3DAABB> *colliders_;
    const std::vector<C_CollisionLayer> *layers_;
    // Null for a node whose rows have not been seen as movers yet.
    std::vector<C_ColliderMover> *movers_;
    std::uint32_t flags_;
    std::uint32_t firstRecord_;
};

// The collider index singleton (docs/design/collision-broad-phase.md): every
// collider of the world filed in one ColliderGrid, statics once per change
// and awake movers once per build. Records are copies keyed by entity id.
// Built by IRPrefab::ColliderIndex::build; derived, so never saved.
struct C_ColliderIndex {
    static constexpr std::uint64_t kNeverBuilt = std::numeric_limits<std::uint64_t>::max();

    IRPrefab::Spatial::ColliderGrid grid_;
    // This build's awake colliders; C_ColliderMover::record_ indexes it.
    std::vector<IRPrefab::Spatial::ColliderHit> movers_;
    // The UPDATE tick of the last build, and of the build before it.
    std::uint64_t tick_ = kNeverBuilt;
    std::uint64_t previousTick_ = kNeverBuilt;
    std::size_t staticSolidCount_ = 0;
    std::size_t solidCount_ = 0;
    // Listeners a response contact can name: static response solids that
    // listen, plus every awake collider that listens.
    std::size_t staticListenerCount_ = 0;
    std::size_t listenerCount_ = 0;
    std::vector<IRPrefab::Spatial::ColliderRecord> staticResponseSolids_;
    std::vector<IRPrefab::Spatial::ColliderRecord> responseSolids_;
    bool rebuildStaticResponseSolids_ = false;
    IREntity::PreDestroyHookId destroyHook_ = IREntity::kInvalidPreDestroyHookId;
    // The statics the last build filed for the first time, sorted by id. Their
    // memberships attach at the next structural flush, so until then this is
    // the destroy hook's only record of the boxes they were filed under.
    std::vector<IRPrefab::Spatial::ColliderRecord> firstSight_;

    // Build scratch, kept for its capacity.
    std::vector<IRPrefab::Spatial::ColliderGridRemoval> removals_;
    std::vector<IRPrefab::Spatial::ColliderRecord> adopted_;
    std::vector<ColliderIndexMoverNode> moverNodes_;
    std::vector<int> moverNodeLengths_;
    std::vector<IRJob::RowChunk> chunks_;

    // The manager keeps its hooks across `destroyAllEntities`, so a hook left
    // behind would run beside the next index's own on every destroy.
    void onDestroy() {
        IREntity::getEntityManager().unregisterPreDestroyHook(destroyHook_);
        destroyHook_ = IREntity::kInvalidPreDestroyHookId;
    }
};

} // namespace IRComponents

#endif /* COMPONENT_COLLIDER_INDEX_H */
