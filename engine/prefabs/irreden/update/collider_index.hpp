#ifndef IR_PREFAB_COLLIDER_INDEX_H
#define IR_PREFAB_COLLIDER_INDEX_H

// IRPrefab::ColliderIndex — the shared collider index
// (docs/design/collision-broad-phase.md, "The tiers" and "The structure").
//
//   static    C_Static + C_Settled   filed once, not visited while settled
//   settling  C_Static alone         upserted by every build until promoted
//   awake     no C_Static            re-binned by every build, with its sweep
//
// `build` is the one function that maintains it. `BUILD_COLLIDER_INDEX` calls
// it after `PROPAGATE_TRANSFORM`, and a consumer that finds the index without
// this tick's stamp calls it itself; it is a no-op once the stamp is current.

#include <irreden/ir_entity.hpp>
#include <irreden/ir_job.hpp>
#include <irreden/ir_profile.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_time.hpp>

#include <irreden/entity/components/component_world_transform.hpp>
#include <irreden/spatial/collider_grid.hpp>
#include <irreden/system/components/component_static.hpp>
#include <irreden/update/components/component_collider_index.hpp>
#include <irreden/update/components/component_collider_indexed.hpp>
#include <irreden/update/components/component_collider_iso3d_aabb.hpp>
#include <irreden/update/components/component_collider_mover.hpp>
#include <irreden/update/components/component_collision_layer.hpp>
#include <irreden/update/components/component_collision_response.hpp>
#include <irreden/update/components/component_contact_event.hpp>
#include <irreden/update/components/component_velocity_3d.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace IRPrefab::ColliderIndex {

/// What a consumer would otherwise read from the other entity of a pair,
/// carried in `ColliderRecord::flags_`.
enum RecordFlag : std::uint32_t {
    /// The layer is solid.
    kSolid = 1u << 0u,
    /// The entity carries `C_CollisionResponse`.
    kResponseBody = 1u << 1u,
    /// The entity carries `C_ContactEvent`.
    kListener = 1u << 2u,
    /// An awake record whose displacement is its travel since the previous
    /// build; its filed box is grown back along it.
    kSwept = 1u << 3u,
    /// Reserved for sleeping bodies; no build sets it yet.
    kSleeper = 1u << 4u,
    /// An awake record: the collider is not declared static.
    kAwake = 1u << 5u,
};

/// Static partitions a build re-sorts at most; the rest keep their entries
/// in the unsorted tail that queries scan, until a later build.
inline constexpr std::size_t kStaticSortsPerBuild = 64;
inline constexpr std::size_t kMaxDirectResponseSolids = 64;

/// One build's work. `rows_` is each row or record the build touched: awake
/// movers, settling rows and evicted rows. `pairs_` counts candidate pairs
/// tested, and a build tests none. `built_` is false when the index already
/// carried this tick and the call changed nothing.
struct BuildCounts {
    std::uint64_t rows_ = 0;
    std::uint64_t pairs_ = 0;
    bool built_ = false;
};

namespace detail {

inline Spatial::ColliderBox worldBox(
    const IRComponents::C_WorldTransform &transform,
    const IRComponents::C_ColliderIso3DAABB &collider
) {
    const IRMath::vec3 center = transform.translation_ + collider.centerOffset_;
    return Spatial::ColliderBox{center - collider.halfExtents_, center + collider.halfExtents_};
}

inline Spatial::ColliderRecord record(
    IREntity::EntityId entity,
    const IRComponents::C_WorldTransform &transform,
    const IRComponents::C_ColliderIso3DAABB &collider,
    const IRComponents::C_CollisionLayer &layer,
    std::uint32_t nodeFlags
) {
    const IRMath::vec3 translationMagnitude = IRMath::abs(transform.translation_);
    const IRMath::vec3 offsetMagnitude = IRMath::abs(collider.centerOffset_);
    const IRMath::vec3 halfMagnitude = IRMath::abs(collider.halfExtents_);
    const float contactMagnitude =
        IRMath::max(
            translationMagnitude.x,
            IRMath::max(translationMagnitude.y, translationMagnitude.z)
        ) +
        IRMath::max(offsetMagnitude.x, IRMath::max(offsetMagnitude.y, offsetMagnitude.z)) +
        IRMath::max(halfMagnitude.x, IRMath::max(halfMagnitude.y, halfMagnitude.z));
    return Spatial::ColliderRecord{
        entity,
        worldBox(transform, collider),
        layer.layer_,
        layer.collidesWithMask_,
        nodeFlags | (layer.isSolid_ ? kSolid : 0u),
        contactMagnitude
    };
}

inline IRComponents::C_ColliderIndexed membershipOf(const Spatial::ColliderRecord &filed) {
    return IRComponents::C_ColliderIndexed{
        filed.box_.min_,
        filed.box_.max_,
        filed.layer_,
        filed.mask_,
        filed.flags_,
        filed.contactMagnitude_
    };
}

inline bool filedFrom(
    const IRComponents::C_ColliderIndexed &membership, const Spatial::ColliderRecord &current
) {
    return membership.filedMin_ == current.box_.min_ && membership.filedMax_ == current.box_.max_ &&
           membership.filedLayer_ == current.layer_ && membership.filedMask_ == current.mask_ &&
           membership.filedFlags_ == current.flags_ &&
           membership.filedContactMagnitude_ == current.contactMagnitude_;
}

inline bool nodeHas(const IREntity::ArchetypeNode *node, IREntity::ComponentId component) {
    return component != IREntity::kNullComponent && node->type_.contains(component);
}

/// The record flags every row of a node shares.
inline std::uint32_t nodeFlags(const IREntity::ArchetypeNode *node) {
    IREntity::EntityManager &entities = IREntity::getEntityManager();
    std::uint32_t flags = 0u;
    if (nodeHas(node, entities.findComponentType<IRComponents::C_CollisionResponse>())) {
        flags |= kResponseBody;
    }
    if (nodeHas(node, entities.findComponentType<IRComponents::C_ContactEvent>())) {
        flags |= kListener;
    }
    return flags;
}

inline IREntity::EntityId rowEntity(const IREntity::ArchetypeNode *node, int row) {
    return node->entities_[row] & IREntity::IR_ENTITY_ID_BITS;
}

inline bool responseSolid(std::uint32_t flags) {
    return (flags & kSolid) != 0u && (flags & kResponseBody) == 0u;
}

inline Spatial::ColliderRecord
filedRecord(IREntity::EntityId entity, const IRComponents::C_ColliderIndexed &membership) {
    return Spatial::ColliderRecord{
        entity,
        Spatial::ColliderBox{membership.filedMin_, membership.filedMax_},
        membership.filedLayer_,
        membership.filedMask_,
        membership.filedFlags_,
        membership.filedContactMagnitude_
    };
}

inline void removeStaticResponseSolid(
    IRComponents::C_ColliderIndex &index, IREntity::EntityId entity, std::uint32_t filedFlags
) {
    IR_ASSERT(index.staticSolidCount_ > 0, "Collider index static solid count underflow");
    if ((filedFlags & kListener) != 0u) {
        IR_ASSERT(index.staticListenerCount_ > 0, "Collider index static listener count underflow");
        --index.staticListenerCount_;
    }
    const std::size_t previousCount = index.staticSolidCount_--;
    if (previousCount > kMaxDirectResponseSolids) {
        index.rebuildStaticResponseSolids_ = index.staticSolidCount_ <= kMaxDirectResponseSolids;
        return;
    }
    if (index.rebuildStaticResponseSolids_) {
        return;
    }
    const auto found = std::find_if(
        index.staticResponseSolids_.begin(),
        index.staticResponseSolids_.end(),
        [entity](const Spatial::ColliderRecord &record) { return record.id_ == entity; }
    );
    IR_ASSERT(found != index.staticResponseSolids_.end(), "Static response solid is untracked");
    index.staticResponseSolids_.erase(found);
}

inline void addStaticResponseSolid(
    IRComponents::C_ColliderIndex &index, const Spatial::ColliderRecord &record
) {
    ++index.staticSolidCount_;
    if ((record.flags_ & kListener) != 0u) {
        ++index.staticListenerCount_;
    }
    if (index.staticSolidCount_ > kMaxDirectResponseSolids) {
        index.staticResponseSolids_.clear();
        index.rebuildStaticResponseSolids_ = false;
        return;
    }
    if (!index.rebuildStaticResponseSolids_) {
        index.staticResponseSolids_.push_back(record);
    }
}

/// The first-sight filing of `entity` by the last build, or null.
inline const Spatial::ColliderRecord *
firstSightOf(const IRComponents::C_ColliderIndex &index, IREntity::EntityId entity) {
    const auto found = std::lower_bound(
        index.firstSight_.begin(),
        index.firstSight_.end(),
        entity,
        [](const Spatial::ColliderRecord &filed, IREntity::EntityId id) { return filed.id_ < id; }
    );
    return found != index.firstSight_.end() && found->id_ == entity ? &*found : nullptr;
}

/// Takes a destroyed static collider's entries out at once, including one
/// filed by a build whose membership attach has not flushed yet. Hooks do not
/// fire during `destroyAllEntities`, where the index dies with the world.
inline void ensureDestroyHook(IRComponents::C_ColliderIndex &index) {
    if (index.destroyHook_ != IREntity::kInvalidPreDestroyHookId) {
        return;
    }
    index.destroyHook_ =
        IREntity::getEntityManager().registerPreDestroyHook([](IREntity::EntityId destroyed) {
            IRComponents::C_ColliderIndex *live =
                IREntity::singletonOrNull<IRComponents::C_ColliderIndex>();
            if (live == nullptr) {
                return;
            }
            const IREntity::EntityId id = destroyed & IREntity::IR_ENTITY_ID_BITS;
            const auto indexed =
                IREntity::getComponentOptional<IRComponents::C_ColliderIndexed>(destroyed);
            Spatial::ColliderGridRemoval removal{id, {}};
            if (indexed) {
                removal.box_ =
                    Spatial::ColliderBox{indexed.value()->filedMin_, indexed.value()->filedMax_};
                if (detail::responseSolid(indexed.value()->filedFlags_)) {
                    removeStaticResponseSolid(*live, id, indexed.value()->filedFlags_);
                }
            } else if (const Spatial::ColliderRecord *filed = firstSightOf(*live, id)) {
                removal.box_ = filed->box_;
                if (detail::responseSolid(filed->flags_)) {
                    removeStaticResponseSolid(*live, id, filed->flags_);
                }
            } else {
                return;
            }
            live->grid_.removeStatics(std::span<const Spatial::ColliderGridRemoval>(&removal, 1));
        });
}

/// Evict: a row that carries a membership but is no longer a static
/// collider (thawed, or stripped of a collider component) leaves the index.
inline std::uint64_t evict(IRComponents::C_ColliderIndex &index) {
    IREntity::EntityManager &entities = IREntity::getEntityManager();
    const IREntity::ComponentId staticTag = entities.findComponentType<IRComponents::C_Static>();
    const IREntity::Archetype collider = IREntity::getArchetype<
        IRComponents::C_WorldTransform,
        IRComponents::C_ColliderIso3DAABB,
        IRComponents::C_CollisionLayer>();
    std::uint64_t rows = 0;
    for (IREntity::ArchetypeNode *node : IREntity::queryArchetypeNodesSimple(
             IREntity::getArchetype<IRComponents::C_ColliderIndexed>()
         )) {
        if (nodeHas(node, staticTag) && std::includes(
                                            node->type_.begin(),
                                            node->type_.end(),
                                            collider.begin(),
                                            collider.end()
                                        )) {
            continue;
        }
        const auto &indexed = IREntity::getComponentData<IRComponents::C_ColliderIndexed>(node);
        for (int row = 0; row < node->length_; ++row) {
            const IREntity::EntityId entity = rowEntity(node, row);
            if (responseSolid(indexed[row].filedFlags_)) {
                removeStaticResponseSolid(index, entity, indexed[row].filedFlags_);
            }
            index.removals_.push_back(
                Spatial::ColliderGridRemoval{
                    entity,
                    Spatial::ColliderBox{indexed[row].filedMin_, indexed[row].filedMax_}
                }
            );
            IREntity::removeComponentDeferred<IRComponents::C_ColliderIndexed>(entity);
        }
        rows += static_cast<std::uint64_t>(node->length_);
    }
    return rows;
}

/// Adopt: every settling collider is read again on every build, as a deriving
/// system must until the row is promoted, and filed again when its record no
/// longer matches the one its entries were filed from. The membership is
/// attached on the first build that sees the row, while it is still
/// settling, so the move costs the row no settling round.
inline std::uint64_t adopt(IRComponents::C_ColliderIndex &index) {
    IREntity::EntityManager &entities = IREntity::getEntityManager();
    const IREntity::ComponentId staticTag = entities.findComponentType<IRComponents::C_Static>();
    if (staticTag == IREntity::kNullComponent) {
        return 0;
    }
    const IREntity::ComponentId settledTag = entities.findComponentType<IRComponents::C_Settled>();
    const IREntity::ComponentId indexedType =
        IREntity::getComponentType<IRComponents::C_ColliderIndexed>();
    IREntity::Archetype include = IREntity::getArchetype<
        IRComponents::C_WorldTransform,
        IRComponents::C_ColliderIso3DAABB,
        IRComponents::C_CollisionLayer>();
    include.insert(staticTag);
    const IREntity::Archetype exclude = settledTag == IREntity::kNullComponent
                                            ? IREntity::Archetype{}
                                            : IREntity::Archetype{settledTag};
    std::uint64_t rows = 0;
    for (IREntity::ArchetypeNode *node : IREntity::queryArchetypeNodesSimple(include, exclude)) {
        if (node->length_ == 0) {
            continue;
        }
        const auto &transforms = IREntity::getComponentData<IRComponents::C_WorldTransform>(node);
        const auto &colliders = IREntity::getComponentData<IRComponents::C_ColliderIso3DAABB>(node);
        const auto &layers = IREntity::getComponentData<IRComponents::C_CollisionLayer>(node);
        std::vector<IRComponents::C_ColliderIndexed> *indexed =
            nodeHas(node, indexedType)
                ? &IREntity::getComponentData<IRComponents::C_ColliderIndexed>(node)
                : nullptr;
        const std::uint32_t flags = nodeFlags(node);
        std::vector<IRComponents::C_ColliderIndexed> memberships;
        if (indexed == nullptr) {
            memberships.reserve(static_cast<std::size_t>(node->length_));
        }
        for (int row = 0; row < node->length_; ++row) {
            const IREntity::EntityId entity = rowEntity(node, row);
            const Spatial::ColliderRecord current =
                record(entity, transforms[row], colliders[row], layers[row], flags);
            if (indexed == nullptr) {
                index.adopted_.push_back(current);
                index.firstSight_.push_back(current);
                memberships.push_back(membershipOf(current));
                if (responseSolid(current.flags_)) {
                    addStaticResponseSolid(index, current);
                }
                continue;
            }
            IRComponents::C_ColliderIndexed &membership = (*indexed)[row];
            if (filedFrom(membership, current)) {
                continue;
            }
            index.adopted_.push_back(current);
            index.removals_.push_back(
                Spatial::ColliderGridRemoval{
                    entity,
                    Spatial::ColliderBox{membership.filedMin_, membership.filedMax_}
                }
            );
            if (responseSolid(membership.filedFlags_)) {
                removeStaticResponseSolid(index, entity, membership.filedFlags_);
            }
            if (responseSolid(current.flags_)) {
                addStaticResponseSolid(index, current);
            }
            membership = membershipOf(current);
        }
        if (indexed == nullptr) {
            IREntity::setComponentForNodeDeferred(*node, std::move(memberships));
        }
        rows += static_cast<std::uint64_t>(node->length_);
    }
    return rows;
}

/// Movers: every collider that is not declared static gets one record this
/// build, filled across workers into `movers_` in node and row order.
inline std::uint64_t rebinMovers(IRComponents::C_ColliderIndex &index, std::uint64_t tick) {
    IREntity::EntityManager &entities = IREntity::getEntityManager();
    const IREntity::ComponentId staticTag = entities.findComponentType<IRComponents::C_Static>();
    const IREntity::ComponentId moverType =
        IREntity::getComponentType<IRComponents::C_ColliderMover>();
    const IREntity::ComponentId velocityType =
        entities.findComponentType<IRComponents::C_Velocity3D>();
    const IREntity::Archetype exclude = staticTag == IREntity::kNullComponent
                                            ? IREntity::Archetype{}
                                            : IREntity::Archetype{staticTag};
    index.moverNodes_.clear();
    index.moverNodeLengths_.clear();
    std::uint32_t total = 0;
    for (IREntity::ArchetypeNode *node : IREntity::queryArchetypeNodesSimple(
             IREntity::getArchetype<
                 IRComponents::C_WorldTransform,
                 IRComponents::C_ColliderIso3DAABB,
                 IRComponents::C_CollisionLayer>(),
             exclude
         )) {
        std::uint32_t flags = nodeFlags(node) | kAwake;
        if (nodeHas(node, velocityType) && nodeHas(node, moverType)) {
            flags |= kSwept;
        }
        index.moverNodes_.push_back(
            IRComponents::ColliderIndexMoverNode{
                node,
                &IREntity::getComponentData<IRComponents::C_WorldTransform>(node),
                &IREntity::getComponentData<IRComponents::C_ColliderIso3DAABB>(node),
                &IREntity::getComponentData<IRComponents::C_CollisionLayer>(node),
                nodeHas(node, moverType)
                    ? &IREntity::getComponentData<IRComponents::C_ColliderMover>(node)
                    : nullptr,
                flags,
                total
            }
        );
        index.moverNodeLengths_.push_back(node->length_);
        total += static_cast<std::uint32_t>(node->length_);
    }
    index.movers_.resize(total);

    const std::uint64_t previousTick = index.previousTick_;
    IRJob::parallelChunks(
        index.moverNodeLengths_,
        index.chunks_,
        [&index, tick, previousTick](int nodeIndex, int rowBegin, int rowEnd) {
            const IRComponents::ColliderIndexMoverNode &mover = index.moverNodes_[nodeIndex];
            for (int row = rowBegin; row < rowEnd; ++row) {
                const IRComponents::C_WorldTransform &transform = (*mover.transforms_)[row];
                const std::uint32_t slot = mover.firstRecord_ + static_cast<std::uint32_t>(row);
                std::uint32_t flags = mover.flags_;
                IRMath::vec3 displacement(0.0f);
                if (mover.movers_ != nullptr) {
                    IRComponents::C_ColliderMover &state = (*mover.movers_)[row];
                    // A row not seen in the previous build (first seen, or
                    // back from a thaw) is not swept from a stale start.
                    if ((flags & kSwept) != 0u && state.tick_ == previousTick) {
                        displacement = transform.translation_ - state.previousTranslation_;
                    } else {
                        flags &= ~kSwept;
                    }
                    state.previousTranslation_ = transform.translation_;
                    state.record_ = slot;
                    state.tick_ = tick;
                }
                index.movers_[slot] = Spatial::ColliderHit{
                    record(
                        rowEntity(mover.node_, row),
                        transform,
                        (*mover.colliders_)[row],
                        (*mover.layers_)[row],
                        flags
                    ),
                    displacement,
                    slot
                };
            }
        }
    );

    // First sight attaches the sweep state, one staged attach per node from
    // the main thread, so the archetype order it produces does not depend on
    // the workers.
    for (const IRComponents::ColliderIndexMoverNode &mover : index.moverNodes_) {
        if (mover.movers_ != nullptr || mover.node_->length_ == 0) {
            continue;
        }
        std::vector<IRComponents::C_ColliderMover> states;
        states.reserve(static_cast<std::size_t>(mover.node_->length_));
        for (int row = 0; row < mover.node_->length_; ++row) {
            states.push_back(
                IRComponents::C_ColliderMover{
                    (*mover.transforms_)[row].translation_,
                    mover.firstRecord_ + static_cast<std::uint32_t>(row),
                    tick
                }
            );
        }
        IREntity::setComponentForNodeDeferred(*mover.node_, std::move(states));
    }

    index.grid_.clearMovers();
    for (const Spatial::ColliderHit &hit : index.movers_) {
        index.grid_.insertMover(hit.record_, hit.displacement_, hit.moverIndex_);
    }
    return total;
}

inline bool
removedThisBuild(const IRComponents::C_ColliderIndex &index, IREntity::EntityId entity) {
    const auto found = std::lower_bound(
        index.removals_.begin(),
        index.removals_.end(),
        entity,
        [](const Spatial::ColliderGridRemoval &removal, IREntity::EntityId id) {
            return removal.id_ < id;
        }
    );
    return found != index.removals_.end() && found->id_ == entity;
}

inline void rebuildStaticResponseSolids(IRComponents::C_ColliderIndex &index) {
    index.staticResponseSolids_.clear();
    for (IREntity::ArchetypeNode *node : IREntity::queryArchetypeNodesSimple(
             IREntity::getArchetype<IRComponents::C_ColliderIndexed>()
         )) {
        const auto &memberships = IREntity::getComponentData<IRComponents::C_ColliderIndexed>(node);
        for (int row = 0; row < node->length_; ++row) {
            const IREntity::EntityId entity = rowEntity(node, row);
            if (removedThisBuild(index, entity) || !responseSolid(memberships[row].filedFlags_)) {
                continue;
            }
            index.staticResponseSolids_.push_back(filedRecord(entity, memberships[row]));
        }
    }
    for (const Spatial::ColliderRecord &adopted : index.adopted_) {
        if (responseSolid(adopted.flags_)) {
            index.staticResponseSolids_.push_back(adopted);
        }
    }
    IR_ASSERT(
        index.staticResponseSolids_.size() == index.staticSolidCount_,
        "Collider index static response-solid rebuild count differs"
    );
    index.rebuildStaticResponseSolids_ = false;
}

} // namespace detail

/// The index, or null before the first build.
inline const IRComponents::C_ColliderIndex *indexOrNull() {
    return IREntity::singletonOrNull<IRComponents::C_ColliderIndex>();
}

/// Brings the index up to this UPDATE tick: evicts, adopts and re-bins the
/// awake movers, then sorts. A no-op that returns `built_ == false` when the
/// index already carries this tick. Main thread only; the membership and
/// sweep-state attaches it queues apply at the next structural flush.
inline BuildCounts build() {
    IR_ASSERT_MAIN_THREAD();
    IRComponents::C_ColliderIndex &index = IREntity::singleton<IRComponents::C_ColliderIndex>();
    const std::uint64_t tick = IRSystem::getEventTickCount(IRTime::Events::UPDATE);
    if (index.tick_ == tick) {
        return BuildCounts{};
    }
    IR_PROFILE_SCOPE("buildColliderIndex");
    detail::ensureDestroyHook(index);
    index.previousTick_ = index.tick_;
    index.tick_ = tick;

    BuildCounts counts;
    counts.built_ = true;
    index.removals_.clear();
    index.adopted_.clear();
    index.firstSight_.clear();
    counts.rows_ += detail::evict(index);
    counts.rows_ += detail::adopt(index);
    std::sort(
        index.firstSight_.begin(),
        index.firstSight_.end(),
        [](const Spatial::ColliderRecord &a, const Spatial::ColliderRecord &b) {
            return a.id_ < b.id_;
        }
    );
    std::sort(
        index.removals_.begin(),
        index.removals_.end(),
        [](const Spatial::ColliderGridRemoval &a, const Spatial::ColliderGridRemoval &b) {
            return a.id_ < b.id_;
        }
    );
    index.grid_.removeStatics(index.removals_);
    for (const Spatial::ColliderRecord &adopted : index.adopted_) {
        index.grid_.insertStatic(adopted);
    }
    counts.rows_ += detail::rebinMovers(index, tick);
    index.grid_.build(kStaticSortsPerBuild);
    if (index.rebuildStaticResponseSolids_) {
        detail::rebuildStaticResponseSolids(index);
    }
    index.solidCount_ = index.staticSolidCount_;
    index.listenerCount_ = index.staticListenerCount_;
    index.responseSolids_ = index.staticResponseSolids_;
    for (const Spatial::ColliderHit &mover : index.movers_) {
        if ((mover.record_.flags_ & kListener) != 0u) {
            ++index.listenerCount_;
        }
        if (detail::responseSolid(mover.record_.flags_)) {
            ++index.solidCount_;
            if (index.solidCount_ <= kMaxDirectResponseSolids) {
                index.responseSolids_.push_back(mover.record_);
            } else {
                index.responseSolids_.clear();
            }
        }
    }
    IR_ASSERT(
        index.solidCount_ > kMaxDirectResponseSolids ||
            index.responseSolids_.size() == index.solidCount_,
        "Collider index direct response-solid list differs from its count"
    );
    return counts;
}

} // namespace IRPrefab::ColliderIndex

#endif /* IR_PREFAB_COLLIDER_INDEX_H */
