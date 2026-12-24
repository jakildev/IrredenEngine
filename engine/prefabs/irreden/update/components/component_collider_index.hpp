#ifndef COMPONENT_COLLIDER_INDEX_H
#define COMPONENT_COLLIDER_INDEX_H

#include <irreden/ir_entity.hpp>
#include <irreden/ir_job.hpp>
#include <irreden/spatial/collider_grid.hpp>
#include <irreden/system/ir_system_types.hpp>

#include <irreden/entity/components/component_world_transform.hpp>
#include <irreden/entity/components/component_local_transform.hpp>
#include <irreden/math/ir_math_types.hpp>
#include <irreden/update/components/component_collider_iso3d_aabb.hpp>
#include <irreden/update/components/component_collision_layer.hpp>
#include <irreden/update/components/component_collision_response.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace IRComponents {

struct C_ColliderMover;

// One archetype node of awake colliders this build samples, its columns
// resolved on the main thread for the workers that fill its records.
struct ColliderIndexMoverNode {
    IREntity::ArchetypeNode *node_;
    const std::vector<C_WorldTransform> *transforms_;
    const std::vector<C_ColliderIso3DAABB> *colliders_;
    const std::vector<C_CollisionLayer> *layers_;
    // Null for a node whose rows have not been seen as movers yet.
    std::vector<C_ColliderMover> *movers_;
    std::uint32_t flags_;
    std::uint32_t firstRecord_;
    // The build that last sampled the node's cadence class before this one.
    std::uint64_t previousTick_;
};

// The awake colliders of one cadence class above 0, held between the updates
// the class is due in. `stamp_` is the UPDATE tick they were sampled at and
// `previousStamp_` the sampling before it.
struct ColliderClassPartition {
    IRPrefab::Spatial::ColliderGrid grid_;
    std::vector<IRPrefab::Spatial::ColliderHit> movers_;
    // What `C_ColliderMover::record_` counts from for this class's rows.
    std::uint32_t firstRecord_ = 0;
    std::uint64_t stamp_ = std::numeric_limits<std::uint64_t>::max();
    std::uint64_t previousStamp_ = std::numeric_limits<std::uint64_t>::max();
    std::size_t solidCount_ = 0;
    std::size_t listenerCount_ = 0;
    std::size_t bodyContactCount_ = 0;
    // The index's `filingCount_` when `movers_` last changed.
    std::uint64_t filing_ = 0;
    // Empty above the direct response-solid limit.
    std::vector<IRPrefab::Spatial::ColliderRecord> responseSolids_;

    // Refile scratch, kept for its capacity.
    std::vector<IRPrefab::Spatial::ColliderHit> refiled_;
    std::vector<std::uint8_t> kept_;
};

struct CollisionSleepEvidence {
    std::uint64_t lastTick_ = 0;
    std::uint64_t interval_ = 1;
    std::uint32_t count_ = 0;
    IRMath::vec3 localTranslation_{0.0f};
    IRMath::vec3 worldTranslation_{0.0f};
    C_ColliderIso3DAABB collider_{};
    C_CollisionLayer layer_{};
    float restitution_ = 0.0f;
    float friction_ = 0.0f;
    float restSpeed_ = 0.0f;
    float floorZ_ = 0.0f;
    bool hasFloor_ = false;
    bool restOnSupport_ = false;
    bool floorSupport_ = false;
    std::vector<IREntity::EntityId> supports_;
};

// The collider index singleton (docs/design/collision-broad-phase.md): every
// collider of the world filed in a ColliderGrid, statics once per change and
// awake movers once per build their cadence class is due in. `grid_` holds the
// statics and the class 0 movers, `partitions_` the movers of the classes
// above 0. Records are copies keyed by entity id.
// Built by IRPrefab::ColliderIndex::build; derived, so never saved.
struct C_ColliderIndex {
    static constexpr std::uint64_t kNeverBuilt = std::numeric_limits<std::uint64_t>::max();

    IRPrefab::Spatial::ColliderGrid grid_;
    // Entry c - 1 is cadence class c.
    std::array<ColliderClassPartition, IRSystem::kCadenceClassCount - 1> partitions_;
    // The awake colliders this build sampled, the rows of each fresh class
    // together in class order; C_ColliderMover::record_ indexes it.
    std::vector<IRPrefab::Spatial::ColliderHit> movers_;
    // Class c's records are movers_[classBegin_[c] .. classBegin_[c + 1]).
    std::array<std::uint32_t, IRSystem::kCadenceClassCount + 1> classBegin_{};
    // One bit per class: the classes this build sampled, and the classes whose
    // colliders take no part in collision.
    std::uint8_t freshClasses_ = 0;
    std::uint8_t disabledClasses_ = 0;
    // The UPDATE tick of the last build, and of the build before it. Both are
    // class 0's stamps as well: every build samples class 0.
    std::uint64_t tick_ = kNeverBuilt;
    std::uint64_t previousTick_ = kNeverBuilt;
    bool rebuildRequired_ = false;
    std::size_t staticSolidCount_ = 0;
    std::size_t solidCount_ = 0;
    // Listeners a response contact can name: static response solids that
    // listen, plus every filed awake collider that listens.
    std::size_t staticListenerCount_ = 0;
    std::size_t listenerCount_ = 0;
    // Bodies this build sampled that respond to other bodies (`kBodyContact`).
    std::size_t bodyContactCount_ = 0;
    // Partition filings so far, of every class above 0.
    std::uint64_t filingCount_ = 0;
    // Monotonic high-water mark used to make broad-phase query padding at
    // least as conservative as the response narrow phase.
    float maxContactMagnitude_ = 0.0f;
    std::vector<IRPrefab::Spatial::ColliderRecord> staticResponseSolids_;
    std::vector<IRPrefab::Spatial::ColliderRecord> responseSolids_;
    bool rebuildStaticResponseSolids_ = false;
    IREntity::PreDestroyHookId destroyHook_ = IREntity::kInvalidPreDestroyHookId;
    IREntity::TrackedChangeHookId trackedChangeHook_ = IREntity::kInvalidTrackedChangeHookId;
    // The statics the last build filed for the first time, sorted by id. Their
    // memberships attach at the next structural flush, so until then this is
    // the destroy hook's only record of the boxes they were filed under.
    std::vector<IRPrefab::Spatial::ColliderRecord> firstSight_;
    // Static listeners filed during this UPDATE, including re-filings. The
    // collision pass settles listeners that no row tick writes from these ids.
    std::vector<IREntity::EntityId> filedListeners_;

    // Build scratch, kept for its capacity.
    std::vector<IRPrefab::Spatial::ColliderGridRemoval> removals_;
    std::vector<IRPrefab::Spatial::ColliderRecord> adopted_;
    // Immutable mover records from the earlier build in this UPDATE. Populated
    // only for a required same-tick rebuild and retained for scratch capacity.
    std::vector<IRPrefab::Spatial::ColliderHit> previousMovers_;
    std::vector<IREntity::ArchetypeNode *> queriedNodes_;
    std::vector<IRSystem::CadenceClassId> queriedClasses_;
    std::vector<ColliderIndexMoverNode> moverNodes_;
    std::vector<int> moverNodeLengths_;
    std::vector<IRJob::RowChunk> chunks_;

    // Transient collision-sleep state. All ids are full entity ids; no ECS
    // row or grid pointer survives a structural boundary.
    std::unordered_map<IREntity::EntityId, CollisionSleepEvidence> sleepEvidence_;
    std::unordered_map<IREntity::EntityId, std::vector<IREntity::EntityId>> supportSleepers_;
    std::unordered_map<IREntity::EntityId, std::vector<IREntity::EntityId>> sleeperSupports_;
    std::array<std::uint32_t, 32> sleeperLayerCounts_{};
    std::uint32_t sleeperLayerMask_ = 0u;
    std::unordered_set<IREntity::EntityId> queuedWakes_;
    // Filing transitions consumed by collision detection to end or resume
    // held contacts without scanning dormant pairs on quiet updates.
    std::vector<IREntity::EntityId> contactChanged_;
    bool globalInputsInitialized_ = false;
    std::uint64_t globalModifierRevision_ = 0;
    IRMath::vec3 gravityVector_{0.0f};

    // The manager keeps its hooks across `destroyAllEntities`, so a hook left
    // behind would run beside the next index's own on every destroy.
    void onDestroy() {
        IREntity::getEntityManager().unregisterPreDestroyHook(destroyHook_);
        destroyHook_ = IREntity::kInvalidPreDestroyHookId;
        IREntity::getEntityManager().unregisterTrackedChangeHook(trackedChangeHook_);
        trackedChangeHook_ = IREntity::kInvalidTrackedChangeHookId;
    }
};

} // namespace IRComponents

#endif /* COMPONENT_COLLIDER_INDEX_H */
