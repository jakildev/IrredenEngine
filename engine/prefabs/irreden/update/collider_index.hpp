#ifndef IR_PREFAB_COLLIDER_INDEX_H
#define IR_PREFAB_COLLIDER_INDEX_H

// IRPrefab::ColliderIndex — the shared collider index
// (docs/design/collision-broad-phase.md, "The tiers" and "The structure").
//
//   static    C_Static + C_Settled   filed once, not visited while settled
//   settling  C_Static alone         upserted by every build until promoted
//   awake     no C_Static            re-binned by every build, with its sweep
//
// An awake collider of a cadence class above 0 (docs/design/cadence-classes.md)
// is sampled by the builds its class is due in and keeps that record between
// them. A class can also be taken out of collision
// (`IRPrefab::Collision::setClassCollides`).
//
// `build` is the one function that maintains it. `BUILD_COLLIDER_INDEX` calls
// it after `PROPAGATE_TRANSFORM`, and a consumer that finds the index without
// this tick's stamp calls it itself. A current stamp is normally a no-op; a
// queued wake can require a rebuild that preserves sweeps sampled earlier in
// the update.

#include <irreden/ir_entity.hpp>
#include <irreden/ir_job.hpp>
#include <irreden/ir_profile.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_time.hpp>

#include <irreden/entity/components/component_world_transform.hpp>
#include <irreden/entity/components/component_local_transform.hpp>
#include <irreden/common/components/component_modifiers.hpp>
#include <irreden/common/components/component_tags_all.hpp>
#include <irreden/spatial/collider_grid.hpp>
#include <irreden/system/cadence_class_tags.hpp>
#include <irreden/system/components/component_static.hpp>
#include <irreden/update/components/component_body_contact_response.hpp>
#include <irreden/update/components/component_collider_index.hpp>
#include <irreden/update/components/component_collider_indexed.hpp>
#include <irreden/update/components/component_collider_iso3d_aabb.hpp>
#include <irreden/update/components/component_collider_mover.hpp>
#include <irreden/update/components/component_collision_layer.hpp>
#include <irreden/update/components/component_collision_response.hpp>
#include <irreden/update/components/component_contact_event.hpp>
#include <irreden/update/components/component_gravity_3d.hpp>
#include <irreden/update/components/component_velocity_3d.hpp>

#include <algorithm>
#include <utility>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <type_traits>
#include <vector>

namespace IRPrefab::Collision {
void wake(IREntity::EntityId entity);
void drainWakes();
void wakeForGlobalInputChanges(IRComponents::C_ColliderIndex &index);
void auditSleepingInputs(const IRComponents::C_ColliderIndex &index);
} // namespace IRPrefab::Collision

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
    /// A response body that also carries `C_BodyContactResponse`.
    kBodyContact = 1u << 6u,
};

/// Where an awake record's cadence class sits in its flags.
inline constexpr std::uint32_t kClassShift = 8u;
inline constexpr std::uint32_t kClassMask = IRSystem::kCadenceClassCount - 1u;

inline constexpr IRSystem::CadenceClassId flagsClass(std::uint32_t flags) {
    return static_cast<IRSystem::CadenceClassId>((flags >> kClassShift) & kClassMask);
}

inline IRSystem::CadenceClassId recordClass(const Spatial::ColliderRecord &record) {
    return flagsClass(record.flags_);
}

/// Whether `a` samples its colliders more often than `b`; classes of one
/// cadence rank by id.
inline bool fasterClass(IRSystem::CadenceClassId a, IRSystem::CadenceClassId b) {
    const std::uint32_t cadenceA = IRSystem::getCadenceClassCadence(a);
    const std::uint32_t cadenceB = IRSystem::getCadenceClassCadence(b);
    return cadenceA < cadenceB || (cadenceA == cadenceB && a < b);
}

inline constexpr std::uint8_t classBit(IRSystem::CadenceClassId cls) {
    return static_cast<std::uint8_t>(1u << cls);
}

/// Static partitions a build re-sorts at most; the rest keep their entries
/// in the unsorted tail that queries scan, until a later build.
inline constexpr std::size_t kStaticSortsPerBuild = 64;
inline constexpr std::size_t kMaxDirectResponseSolids = 64;

/// One build's work. `rows_` is each row or record the build filed: awake
/// movers, settling rows and evicted rows. `pairs_` counts candidate pairs
/// tested, and a build tests none. `built_` is false when the index already
/// carried this tick and the call changed nothing.
struct BuildCounts {
    std::uint64_t rows_ = 0;
    std::uint64_t pairs_ = 0;
    bool built_ = false;
};

/// Whether `COLLISION_RESPONSE` resolves the two colliders against each other:
/// both opted in, both solid, and each mask selects the other's layer.
inline bool bodiesRespond(const Spatial::ColliderRecord &a, const Spatial::ColliderRecord &b) {
    constexpr std::uint32_t kBody = kSolid | kBodyContact;
    return (a.flags_ & b.flags_ & kBody) == kBody && (a.mask_ & b.layer_) != 0u &&
           (b.mask_ & a.layer_) != 0u;
}

namespace detail {

inline bool boxesOpenOverlap(const Spatial::ColliderBox &a, const Spatial::ColliderBox &b) {
    return a.max_.x > b.min_.x && a.min_.x < b.max_.x && a.max_.y > b.min_.y &&
           a.min_.y < b.max_.y && a.max_.z > b.min_.z && a.min_.z < b.max_.z;
}

inline bool boxesClosedOverlap(const Spatial::ColliderBox &a, const Spatial::ColliderBox &b) {
    return a.max_.x >= b.min_.x && a.min_.x <= b.max_.x && a.max_.y >= b.min_.y &&
           a.min_.y <= b.max_.y && a.max_.z >= b.min_.z && a.min_.z <= b.max_.z;
}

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
        if (nodeHas(node, entities.findComponentType<IRComponents::C_BodyContactResponse>())) {
            flags |= kBodyContact;
        }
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

inline void noteContactChange(IRComponents::C_ColliderIndex &index, IREntity::EntityId entity) {
    index.contactChanged_.push_back(entity & IREntity::IR_ENTITY_ID_BITS);
}

inline void addSleeperLayer(IRComponents::C_ColliderIndex &index, std::uint32_t layer) {
    for (std::uint32_t bit = 0; bit < index.sleeperLayerCounts_.size(); ++bit) {
        const std::uint32_t layerBit = 1u << bit;
        if ((layer & layerBit) == 0u) {
            continue;
        }
        ++index.sleeperLayerCounts_[bit];
        index.sleeperLayerMask_ |= layerBit;
    }
}

inline void removeSleeperLayer(IRComponents::C_ColliderIndex &index, std::uint32_t layer) {
    for (std::uint32_t bit = 0; bit < index.sleeperLayerCounts_.size(); ++bit) {
        const std::uint32_t layerBit = 1u << bit;
        if ((layer & layerBit) == 0u) {
            continue;
        }
        IR_ASSERT(index.sleeperLayerCounts_[bit] > 0u, "Sleeper layer count underflow");
        if (--index.sleeperLayerCounts_[bit] == 0u) {
            index.sleeperLayerMask_ &= ~layerBit;
        }
    }
}

inline void unlinkSleeper(IRComponents::C_ColliderIndex &index, IREntity::EntityId sleeper) {
    const auto found = index.sleeperSupports_.find(sleeper);
    if (found == index.sleeperSupports_.end()) {
        return;
    }
    const auto membership =
        IREntity::getComponentOptional<IRComponents::C_ColliderIndexed>(sleeper);
    IR_ASSERT(membership.has_value(), "Tracked sleeper lacks index membership");
    IR_ASSERT(
        (membership.value()->filedFlags_ & kSleeper) != 0u,
        "Tracked sleeper membership lacks sleeper flag"
    );
    removeSleeperLayer(index, membership.value()->filedLayer_);
    for (IREntity::EntityId support : found->second) {
        auto reverse = index.supportSleepers_.find(support);
        if (reverse == index.supportSleepers_.end()) {
            continue;
        }
        std::erase(reverse->second, sleeper);
        if (reverse->second.empty()) {
            index.supportSleepers_.erase(reverse);
        }
    }
    index.sleeperSupports_.erase(found);
}

inline bool removedThisBuild(const IRComponents::C_ColliderIndex &index, IREntity::EntityId entity);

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
            noteContactChange(*live, id);
            live->sleepEvidence_.erase(id);
            live->queuedWakes_.erase(id);
            unlinkSleeper(*live, id);
            const auto sleepers = live->supportSleepers_.find(id);
            if (sleepers != live->supportSleepers_.end()) {
                const std::vector<IREntity::EntityId> dependents = sleepers->second;
                for (IREntity::EntityId dependent : dependents) {
                    IRPrefab::Collision::wake(dependent);
                }
            }
            const auto indexed =
                IREntity::getComponentOptional<IRComponents::C_ColliderIndexed>(destroyed);
            Spatial::ColliderGridRemoval removal{id, {}};
            if (indexed) {
                removal.box_ =
                    Spatial::ColliderBox{indexed.value()->filedMin_, indexed.value()->filedMax_};
                if (!removedThisBuild(*live, id) &&
                    detail::responseSolid(indexed.value()->filedFlags_)) {
                    removeStaticResponseSolid(*live, id, indexed.value()->filedFlags_);
                }
                if (!removedThisBuild(*live, id) &&
                    (indexed.value()->filedFlags_ & (kSleeper | kListener)) ==
                        (kSleeper | kListener)) {
                    IR_ASSERT(live->staticListenerCount_ > 0, "Sleeper listener count underflow");
                    --live->staticListenerCount_;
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
    index.trackedChangeHook_ =
        IREntity::getEntityManager().registerTrackedChangeHook([](IREntity::EntityId changed) {
            IRComponents::C_ColliderIndex *live =
                IREntity::singletonOrNull<IRComponents::C_ColliderIndex>();
            if (live == nullptr) {
                return;
            }
            const auto dependents = live->supportSleepers_.find(changed);
            if (dependents != live->supportSleepers_.end()) {
                const std::vector<IREntity::EntityId> sleepers = dependents->second;
                for (IREntity::EntityId sleeper : sleepers) {
                    IRPrefab::Collision::wake(sleeper);
                }
            }
            const auto membership =
                IREntity::getComponentOptional<IRComponents::C_ColliderIndexed>(changed);
            if (membership && (membership.value()->filedFlags_ & kSleeper) != 0u) {
                IRPrefab::Collision::wake(changed);
            }
        });
}

/// Evict: a row that carries a membership but is no longer a static
/// collider (thawed, or stripped of a collider component) leaves the index.
inline std::uint64_t evict(IRComponents::C_ColliderIndex &index) {
    IREntity::EntityManager &entities = IREntity::getEntityManager();
    const IREntity::ComponentId staticTag = entities.findComponentType<IRComponents::C_Static>();
    const IREntity::ComponentId sleepingTag =
        entities.findComponentType<IRComponents::C_Sleeping>();
    const IREntity::Archetype collider = IREntity::getArchetype<
        IRComponents::C_WorldTransform,
        IRComponents::C_ColliderIso3DAABB,
        IRComponents::C_CollisionLayer>();
    std::uint64_t rows = 0;
    for (IREntity::ArchetypeNode *node : IREntity::queryArchetypeNodesSimple(
             IREntity::getArchetype<IRComponents::C_ColliderIndexed>()
         )) {
        if ((nodeHas(node, staticTag) || nodeHas(node, sleepingTag)) && std::includes(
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
            noteContactChange(index, entity);
            if ((indexed[row].filedFlags_ & kSleeper) != 0u) {
                unlinkSleeper(index, entity);
            }
            const auto sleepers = index.supportSleepers_.find(entity);
            if (sleepers != index.supportSleepers_.end()) {
                const std::vector<IREntity::EntityId> dependents = sleepers->second;
                for (IREntity::EntityId dependent : dependents) {
                    IRPrefab::Collision::wake(dependent);
                }
            }
            if (responseSolid(indexed[row].filedFlags_)) {
                removeStaticResponseSolid(index, entity, indexed[row].filedFlags_);
            }
            if ((indexed[row].filedFlags_ & (kSleeper | kListener)) == (kSleeper | kListener)) {
                IR_ASSERT(index.staticListenerCount_ > 0, "Sleeper listener count underflow");
                --index.staticListenerCount_;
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
                noteContactChange(index, entity);
                index.adopted_.push_back(current);
                index.firstSight_.push_back(current);
                if ((current.flags_ & kListener) != 0u) {
                    index.filedListeners_.push_back(current.id_);
                }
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
            noteContactChange(index, entity);
            const auto sleepers = index.supportSleepers_.find(entity);
            if (sleepers != index.supportSleepers_.end()) {
                const std::vector<IREntity::EntityId> dependents = sleepers->second;
                for (IREntity::EntityId dependent : dependents) {
                    IRPrefab::Collision::wake(dependent);
                }
            }
            index.adopted_.push_back(current);
            if ((current.flags_ & kListener) != 0u) {
                index.filedListeners_.push_back(current.id_);
            }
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

/// Settles which cadence classes this build samples: the due ones, and one
/// whose last sample is a full cadence old because no build ran when it was
/// due. A class never sampled starts at this tick with whatever is filed in it.
inline void
refreshClassStamps(IRComponents::C_ColliderIndex &index, std::uint64_t tick, bool rebuild) {
    const std::uint8_t sampledThisTick = rebuild ? index.freshClasses_ : std::uint8_t{0};
    index.freshClasses_ = classBit(IRSystem::kDefaultCadenceClass);
    for (IRSystem::CadenceClassId cls = 1; cls < IRSystem::kCadenceClassCount; ++cls) {
        IRComponents::ColliderClassPartition &partition = index.partitions_[cls - 1];
        const bool stamped = partition.stamp_ != IRComponents::C_ColliderIndex::kNeverBuilt;
        if ((index.disabledClasses_ & classBit(cls)) != 0u) {
            if (stamped) {
                partition = IRComponents::ColliderClassPartition{};
            }
            continue;
        }
        const bool fresh =
            IRSystem::cadenceClassDue(IRTime::Events::UPDATE, cls) ||
            (sampledThisTick & classBit(cls)) != 0u ||
            (stamped && tick - partition.stamp_ >= IRSystem::getCadenceClassCadence(cls));
        if (fresh) {
            index.freshClasses_ |= classBit(cls);
        }
        if ((fresh || !stamped) && partition.stamp_ != tick) {
            partition.previousStamp_ = partition.stamp_;
            partition.stamp_ = tick;
        }
    }
}

/// First sight attaches the sweep state, one staged attach per node from the
/// main thread, so the archetype order it produces does not depend on the
/// workers.
inline void attachMoverStates(
    IREntity::ArchetypeNode &node,
    const std::vector<IRComponents::C_WorldTransform> &transforms,
    std::uint32_t firstRecord,
    std::uint64_t tick
) {
    std::vector<IRComponents::C_ColliderMover> states;
    states.reserve(static_cast<std::size_t>(node.length_));
    for (int row = 0; row < node.length_; ++row) {
        states.push_back(
            IRComponents::C_ColliderMover{
                transforms[row].translation_,
                firstRecord + static_cast<std::uint32_t>(row),
                tick
            }
        );
    }
    IREntity::setComponentForNodeDeferred(node, std::move(states));
}

/// Files a class partition's records in its own grid.
inline void filePartition(
    IRComponents::C_ColliderIndex &index, IRComponents::ColliderClassPartition &partition
) {
    partition.grid_.clearMovers();
    partition.solidCount_ = 0;
    partition.listenerCount_ = 0;
    partition.bodyContactCount_ = 0;
    partition.filing_ = ++index.filingCount_;
    partition.responseSolids_.clear();
    for (const Spatial::ColliderHit &hit : partition.movers_) {
        partition.grid_.insertMover(hit.record_, hit.displacement_, hit.moverIndex_);
        index.maxContactMagnitude_ =
            IRMath::max(index.maxContactMagnitude_, hit.record_.contactMagnitude_);
        if ((hit.record_.flags_ & kListener) != 0u) {
            ++partition.listenerCount_;
        }
        if ((hit.record_.flags_ & kBodyContact) != 0u) {
            ++partition.bodyContactCount_;
        }
        if (responseSolid(hit.record_.flags_)) {
            ++partition.solidCount_;
            partition.responseSolids_.push_back(hit.record_);
        }
    }
    if (partition.solidCount_ > kMaxDirectResponseSolids) {
        partition.responseSolids_.clear();
    }
    partition.grid_.build();
}

/// A class this build does not sample keeps its records. A row the class
/// gained since (created, woken, thawed or retagged) is filed where it stands,
/// with no displacement, and one it lost is taken out; both are contact
/// changes, since no test of their pairs is due. With neither, this reads one
/// record per row and files nothing.
inline std::uint64_t
refileHeldClass(IRComponents::C_ColliderIndex &index, IRSystem::CadenceClassId cls) {
    const IREntity::ComponentId moverType =
        IREntity::getComponentType<IRComponents::C_ColliderMover>();
    IRComponents::ColliderClassPartition &partition = index.partitions_[cls - 1];
    const auto heldRecord =
        [&partition](const IRComponents::C_ColliderMover &state, IREntity::EntityId entity) {
            const std::size_t record = state.record_ - partition.firstRecord_;
            const bool held = state.tick_ == partition.stamp_ &&
                              record < partition.movers_.size() &&
                              partition.movers_[record].record_.id_ == entity;
            return held ? &partition.movers_[record] : nullptr;
        };

    std::size_t held = 0;
    bool gained = false;
    for (std::size_t i = 0; i < index.queriedNodes_.size(); ++i) {
        IREntity::ArchetypeNode *node = index.queriedNodes_[i];
        if (index.queriedClasses_[i] != cls || node->length_ == 0) {
            continue;
        }
        if (!nodeHas(node, moverType)) {
            gained = true;
            continue;
        }
        const auto &states = IREntity::getComponentData<IRComponents::C_ColliderMover>(node);
        for (int row = 0; row < node->length_; ++row) {
            if (heldRecord(states[row], rowEntity(node, row)) == nullptr) {
                gained = true;
            } else {
                ++held;
            }
        }
    }
    if (!gained && held == partition.movers_.size()) {
        return 0;
    }

    std::uint64_t filed = 0;
    partition.refiled_.clear();
    partition.kept_.assign(partition.movers_.size(), 0u);
    for (std::size_t i = 0; i < index.queriedNodes_.size(); ++i) {
        IREntity::ArchetypeNode *node = index.queriedNodes_[i];
        if (index.queriedClasses_[i] != cls || node->length_ == 0) {
            continue;
        }
        const auto &transforms = IREntity::getComponentData<IRComponents::C_WorldTransform>(node);
        const auto &colliders = IREntity::getComponentData<IRComponents::C_ColliderIso3DAABB>(node);
        const auto &layers = IREntity::getComponentData<IRComponents::C_CollisionLayer>(node);
        std::vector<IRComponents::C_ColliderMover> *states =
            nodeHas(node, moverType)
                ? &IREntity::getComponentData<IRComponents::C_ColliderMover>(node)
                : nullptr;
        const std::uint32_t flags = nodeFlags(node) | kAwake | (cls << kClassShift);
        const auto firstSlot = static_cast<std::uint32_t>(partition.refiled_.size());
        for (int row = 0; row < node->length_; ++row) {
            const IREntity::EntityId entity = rowEntity(node, row);
            const auto slot = static_cast<std::uint32_t>(partition.refiled_.size());
            const Spatial::ColliderHit *kept =
                states == nullptr ? nullptr : heldRecord((*states)[row], entity);
            if (kept != nullptr) {
                partition.kept_[static_cast<std::size_t>(kept - partition.movers_.data())] = 1u;
                partition.refiled_.push_back(*kept);
            } else {
                partition.refiled_.push_back(
                    Spatial::ColliderHit{
                        record(entity, transforms[row], colliders[row], layers[row], flags)
                    }
                );
                noteContactChange(index, entity);
                ++filed;
                if (states != nullptr) {
                    (*states)[row].previousTranslation_ = transforms[row].translation_;
                    (*states)[row].tick_ = partition.stamp_;
                }
            }
            partition.refiled_.back().moverIndex_ = slot;
        }
        if (states == nullptr) {
            attachMoverStates(*node, transforms, firstSlot, partition.stamp_);
        }
    }
    for (std::size_t record = 0; record < partition.movers_.size(); ++record) {
        if (partition.kept_[record] == 0u) {
            noteContactChange(index, partition.movers_[record].record_.id_);
        }
    }
    // The rows' record numbers move only after the last row was matched
    // against the old ones.
    std::uint32_t slot = 0;
    for (std::size_t i = 0; i < index.queriedNodes_.size(); ++i) {
        IREntity::ArchetypeNode *node = index.queriedNodes_[i];
        if (index.queriedClasses_[i] != cls || node->length_ == 0) {
            continue;
        }
        if (nodeHas(node, moverType)) {
            auto &states = IREntity::getComponentData<IRComponents::C_ColliderMover>(node);
            for (int row = 0; row < node->length_; ++row) {
                states[row].record_ = slot + static_cast<std::uint32_t>(row);
            }
        }
        slot += static_cast<std::uint32_t>(node->length_);
    }
    partition.movers_.swap(partition.refiled_);
    partition.firstRecord_ = 0;
    filePartition(index, partition);
    return filed;
}

/// Movers: every collider that is not declared static and whose cadence class
/// this build samples gets one record, filled across workers into `movers_` in
/// class, node and row order.
inline std::uint64_t
rebinMovers(IRComponents::C_ColliderIndex &index, std::uint64_t tick, bool rebuild) {
    IREntity::EntityManager &entities = IREntity::getEntityManager();
    const IREntity::ComponentId staticTag = entities.findComponentType<IRComponents::C_Static>();
    const IREntity::ComponentId sleepingTag =
        entities.findComponentType<IRComponents::C_Sleeping>();
    const IREntity::ComponentId moverType =
        IREntity::getComponentType<IRComponents::C_ColliderMover>();
    const IREntity::ComponentId velocityType =
        entities.findComponentType<IRComponents::C_Velocity3D>();
    IREntity::Archetype exclude;
    if (staticTag != IREntity::kNullComponent) {
        exclude.insert(staticTag);
    }
    if (sleepingTag != IREntity::kNullComponent) {
        exclude.insert(sleepingTag);
    }
    const IRSystem::CadenceClassTags tags = IRSystem::CadenceClassTags::find();
    index.queriedNodes_ = IREntity::queryArchetypeNodesSimple(
        IREntity::getArchetype<
            IRComponents::C_WorldTransform,
            IRComponents::C_ColliderIso3DAABB,
            IRComponents::C_CollisionLayer>(),
        exclude
    );
    index.queriedClasses_.clear();
    for (const IREntity::ArchetypeNode *node : index.queriedNodes_) {
        index.queriedClasses_.push_back(tags.classOf(node->type_));
    }

    index.moverNodes_.clear();
    index.moverNodeLengths_.clear();
    std::uint32_t total = 0;
    for (IRSystem::CadenceClassId cls = 0; cls < IRSystem::kCadenceClassCount; ++cls) {
        index.classBegin_[cls] = total;
        if ((index.freshClasses_ & classBit(cls)) == 0u) {
            continue;
        }
        const std::uint64_t previousTick = cls == IRSystem::kDefaultCadenceClass
                                               ? index.previousTick_
                                               : index.partitions_[cls - 1].previousStamp_;
        for (std::size_t i = 0; i < index.queriedNodes_.size(); ++i) {
            if (index.queriedClasses_[i] != cls) {
                continue;
            }
            IREntity::ArchetypeNode *node = index.queriedNodes_[i];
            std::uint32_t flags = nodeFlags(node) | kAwake | (cls << kClassShift);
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
                    total,
                    previousTick
                }
            );
            index.moverNodeLengths_.push_back(node->length_);
            total += static_cast<std::uint32_t>(node->length_);
        }
    }
    index.classBegin_[IRSystem::kCadenceClassCount] = total;
    index.movers_.resize(total);

    const auto fillMovers = [&index, tick]<bool PreserveSweep>(std::bool_constant<PreserveSweep>) {
        IRJob::parallelChunks(
            index.moverNodeLengths_,
            index.chunks_,
            [&index, tick](int nodeIndex, int rowBegin, int rowEnd) {
                const IRComponents::ColliderIndexMoverNode &mover = index.moverNodes_[nodeIndex];
                for (int row = rowBegin; row < rowEnd; ++row) {
                    const IRComponents::C_WorldTransform &transform = (*mover.transforms_)[row];
                    const std::uint32_t slot = mover.firstRecord_ + static_cast<std::uint32_t>(row);
                    std::uint32_t flags = mover.flags_;
                    IRMath::vec3 displacement(0.0f);
                    if (mover.movers_ != nullptr) {
                        IRComponents::C_ColliderMover &state = (*mover.movers_)[row];
                        if constexpr (PreserveSweep) {
                            const std::uint32_t previousRecord = state.record_;
                            const IREntity::EntityId entity = rowEntity(mover.node_, row);
                            const bool rebuiltRecord =
                                state.tick_ == tick &&
                                previousRecord < index.previousMovers_.size() &&
                                index.previousMovers_[previousRecord].record_.id_ == entity;
                            if (rebuiltRecord) {
                                const Spatial::ColliderHit &previous =
                                    index.previousMovers_[previousRecord];
                                displacement = previous.displacement_;
                                flags = (flags & ~kSwept) | (previous.record_.flags_ & kSwept);
                            } else {
                                flags &= ~kSwept;
                            }
                        } else if ((flags & kSwept) != 0u && state.tick_ == mover.previousTick_) {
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
    };
    if (rebuild) {
        fillMovers(std::true_type{});
    } else {
        fillMovers(std::false_type{});
    }

    for (const IRComponents::ColliderIndexMoverNode &mover : index.moverNodes_) {
        if (mover.movers_ == nullptr && mover.node_->length_ > 0) {
            attachMoverStates(*mover.node_, *mover.transforms_, mover.firstRecord_, tick);
        }
    }

    index.grid_.clearMovers();
    for (std::uint32_t slot = 0; slot < index.classBegin_[1]; ++slot) {
        const Spatial::ColliderHit &hit = index.movers_[slot];
        index.grid_.insertMover(hit.record_, hit.displacement_, hit.moverIndex_);
        index.maxContactMagnitude_ =
            IRMath::max(index.maxContactMagnitude_, hit.record_.contactMagnitude_);
    }
    for (const Spatial::ColliderRecord &filed : index.adopted_) {
        index.maxContactMagnitude_ =
            IRMath::max(index.maxContactMagnitude_, filed.contactMagnitude_);
    }

    std::uint64_t rows = total;
    for (IRSystem::CadenceClassId cls = 1; cls < IRSystem::kCadenceClassCount; ++cls) {
        IRComponents::ColliderClassPartition &partition = index.partitions_[cls - 1];
        if ((index.disabledClasses_ & classBit(cls)) != 0u) {
            continue;
        }
        if ((index.freshClasses_ & classBit(cls)) == 0u) {
            rows += refileHeldClass(index, cls);
            continue;
        }
        const std::uint32_t begin = index.classBegin_[cls];
        const std::uint32_t end = index.classBegin_[cls + 1];
        partition.firstRecord_ = begin;
        if (begin == end && partition.movers_.empty()) {
            continue;
        }
        partition.movers_.assign(index.movers_.begin() + begin, index.movers_.begin() + end);
        filePartition(index, partition);
    }
    return rows;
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

/// Every collider one query overlaps, statics and the movers of every class.
/// The output is cleared first.
inline void queryColliders(
    const IRComponents::C_ColliderIndex &index,
    const Spatial::ColliderHit &query,
    std::vector<Spatial::ColliderHit> &out,
    std::uint32_t requiredFlags,
    std::uint32_t excludedFlags = 0u
) {
    index.grid_.query(query, out, requiredFlags, excludedFlags);
    for (const IRComponents::ColliderClassPartition &partition : index.partitions_) {
        if (!partition.movers_.empty()) {
            partition.grid_.appendQuery(query, out, requiredFlags, excludedFlags);
        }
    }
}

/// At least as many as the hits `queryColliders` returns for the same
/// arguments, read from the occupancy of the cells it visits.
inline std::size_t queryHitBound(
    const IRComponents::C_ColliderIndex &index,
    const Spatial::ColliderHit &query,
    std::uint32_t requiredFlags,
    std::uint32_t excludedFlags
) {
    using Spatial::detail::ColliderGridOccupancy;
    std::size_t bound =
        ColliderGridOccupancy::hitBound(index.grid_, query, requiredFlags, excludedFlags);
    for (const IRComponents::ColliderClassPartition &partition : index.partitions_) {
        if (!partition.movers_.empty()) {
            bound += ColliderGridOccupancy::hitBound(
                partition.grid_,
                query,
                requiredFlags,
                excludedFlags
            );
        }
    }
    return bound;
}

/// The solids a response body can meet and the listeners a contact can name:
/// the statics, this build's class 0 movers and the held records of the other
/// classes. Counts the bodies this build sampled that respond to each other.
inline void countResponseSolids(IRComponents::C_ColliderIndex &index) {
    index.solidCount_ = index.staticSolidCount_;
    index.listenerCount_ = index.staticListenerCount_;
    index.bodyContactCount_ = 0;
    index.responseSolids_ = index.staticResponseSolids_;
    for (std::uint32_t slot = 0; slot < index.classBegin_[1]; ++slot) {
        const Spatial::ColliderRecord &mover = index.movers_[slot].record_;
        if ((mover.flags_ & kListener) != 0u) {
            ++index.listenerCount_;
        }
        if ((mover.flags_ & kBodyContact) != 0u) {
            ++index.bodyContactCount_;
        }
        if (responseSolid(mover.flags_)) {
            ++index.solidCount_;
            if (index.solidCount_ <= kMaxDirectResponseSolids) {
                index.responseSolids_.push_back(mover);
            }
        }
    }
    for (IRSystem::CadenceClassId cls = 1; cls < IRSystem::kCadenceClassCount; ++cls) {
        const IRComponents::ColliderClassPartition &partition = index.partitions_[cls - 1];
        if ((index.freshClasses_ & classBit(cls)) != 0u) {
            index.bodyContactCount_ += partition.bodyContactCount_;
        }
        index.listenerCount_ += partition.listenerCount_;
        index.solidCount_ += partition.solidCount_;
        if (index.solidCount_ <= kMaxDirectResponseSolids) {
            index.responseSolids_.insert(
                index.responseSolids_.end(),
                partition.responseSolids_.begin(),
                partition.responseSolids_.end()
            );
        }
    }
    if (index.solidCount_ > kMaxDirectResponseSolids) {
        index.responseSolids_.clear();
    }
    IR_ASSERT(
        index.solidCount_ > kMaxDirectResponseSolids ||
            index.responseSolids_.size() == index.solidCount_,
        "Collider index direct response-solid list differs from its count"
    );
}

} // namespace detail

/// The index, or null before the first build.
inline const IRComponents::C_ColliderIndex *indexOrNull() {
    return IREntity::singletonOrNull<IRComponents::C_ColliderIndex>();
}

/// Brings the index up to this UPDATE tick: evicts, adopts and re-bins the
/// awake movers of every class that is due, then sorts. A no-op that returns
/// `built_ == false` when the index already carries this tick and no queued wake
/// requires a rebuild. Main thread only;
/// the membership and sweep-state attaches it queues apply at the next
/// structural flush.
inline BuildCounts build() {
    IR_ASSERT_MAIN_THREAD();
    IRComponents::C_ColliderIndex &index = IREntity::singleton<IRComponents::C_ColliderIndex>();
    IRPrefab::Collision::wakeForGlobalInputChanges(index);
    IRPrefab::Collision::drainWakes();
    IRPrefab::Collision::auditSleepingInputs(index);
    const std::uint64_t tick = IRSystem::getEventTickCount(IRTime::Events::UPDATE);
    if (index.tick_ == tick && !index.rebuildRequired_) {
        return BuildCounts{};
    }
    IR_PROFILE_SCOPE("buildColliderIndex");
    detail::ensureDestroyHook(index);
    const bool rebuild = index.tick_ == tick;
    if (rebuild) {
        std::swap(index.previousMovers_, index.movers_);
    }
    if (!rebuild) {
        index.previousTick_ = index.tick_;
        index.tick_ = tick;
    }
    index.rebuildRequired_ = false;
    detail::refreshClassStamps(index, tick, rebuild);

    BuildCounts counts;
    counts.built_ = true;
    index.removals_.clear();
    index.adopted_.clear();
    index.firstSight_.clear();
    if (!rebuild) {
        index.filedListeners_.clear();
    }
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
    counts.rows_ += detail::rebinMovers(index, tick, rebuild);
    index.grid_.build(kStaticSortsPerBuild);
    if (index.rebuildStaticResponseSolids_) {
        detail::rebuildStaticResponseSolids(index);
    }
    detail::countResponseSolids(index);
    return counts;
}

} // namespace IRPrefab::ColliderIndex

namespace IRPrefab::Collision {

inline constexpr std::uint32_t kCollisionSleepRestTicks = 30;

inline void wakeForGlobalInputChanges(IRComponents::C_ColliderIndex &index) {
    const IRComponents::C_GlobalModifiers *globals =
        IREntity::singletonOrNull<IRComponents::C_GlobalModifiers>();
    const std::uint64_t modifierRevision = globals == nullptr ? 0u : globals->revision_;
    const IRComponents::C_Gravity3D *gravity =
        IREntity::singletonOrNull<IRComponents::C_Gravity3D>();
    const IRMath::vec3 gravityVector =
        gravity == nullptr ? IRMath::vec3(0.0f) : gravity->getVector();
    if (!index.globalInputsInitialized_) {
        index.globalInputsInitialized_ = true;
        index.globalModifierRevision_ = modifierRevision;
        index.gravityVector_ = gravityVector;
        return;
    }
    const bool modifiersChanged = index.globalModifierRevision_ != modifierRevision;
    const bool gravityChanged = index.gravityVector_ != gravityVector;
    index.globalModifierRevision_ = modifierRevision;
    index.gravityVector_ = gravityVector;
    if (!modifiersChanged && !gravityChanged) {
        return;
    }
    std::vector<IREntity::EntityId> wakes;
    wakes.reserve(index.sleeperSupports_.size());
    for (const auto &[sleeper, supports] : index.sleeperSupports_) {
        (void)supports;
        const bool affectedByGravity =
            gravityChanged &&
            IREntity::getComponentOptional<IRComponents::C_HasGravity>(sleeper).has_value();
        const bool affectedByModifiers =
            modifiersChanged &&
            IREntity::getComponentOptional<IRComponents::C_Modifiers>(sleeper).has_value() &&
            !IREntity::getComponentOptional<IRComponents::C_NoGlobalModifiers>(sleeper).has_value();
        if (affectedByGravity || affectedByModifiers) {
            wakes.push_back(sleeper);
        }
    }
    for (IREntity::EntityId sleeper : wakes) {
        wake(sleeper);
    }
}

inline void auditSleepingInputs(const IRComponents::C_ColliderIndex &index) {
#ifndef IR_RELEASE
    for (const auto &[sleeper, supports] : index.sleeperSupports_) {
        (void)supports;
        const auto membership =
            IREntity::getComponentOptional<IRComponents::C_ColliderIndexed>(sleeper);
        const auto world = IREntity::getComponentOptional<IRComponents::C_WorldTransform>(sleeper);
        const auto collider =
            IREntity::getComponentOptional<IRComponents::C_ColliderIso3DAABB>(sleeper);
        const auto layer = IREntity::getComponentOptional<IRComponents::C_CollisionLayer>(sleeper);
        const auto velocity = IREntity::getComponentOptional<IRComponents::C_Velocity3D>(sleeper);
        if (!membership || !world || !collider || !layer || !velocity) {
            continue;
        }
        const Spatial::ColliderRecord current = ColliderIndex::detail::record(
            sleeper,
            **world,
            **collider,
            **layer,
            membership.value()->filedFlags_
        );
        IR_ASSERT(
            ColliderIndex::detail::filedFrom(**membership, current) &&
                velocity.value()->velocity_ == IRMath::vec3(0.0f),
            "Sleeping collider inputs changed without requesting wake"
        );
    }
#else
    (void)index;
#endif
}

namespace detail {

class SleepAttachKeyOwner {
  public:
    static void request(IREntity::EntityId entity, IRComponents::C_ColliderIndexed membership) {
        IREntity::getEntityManager()
            .attachEngineComponentDeferred<
                IRComponents::C_Sleeping,
                IRComponents::C_ColliderIndexed,
                IRComponents::C_ColliderMover>(
                entity,
                IREntity::EngineAttachKey<IRComponents::C_Sleeping>{},
                membership,
                &SleepAttachKeyOwner::canApply,
                &SleepAttachKeyOwner::didApply
            );
    }

    static void cancel(IREntity::EntityId entity) {
        IREntity::getEntityManager().cancelEngineComponentDeferred<IRComponents::C_Sleeping>(
            entity,
            IREntity::EngineAttachKey<IRComponents::C_Sleeping>{}
        );
    }

    static bool canApply(IREntity::EntityId entity) {
        IRComponents::C_ColliderIndex *index =
            IREntity::singletonOrNull<IRComponents::C_ColliderIndex>();
        if (index == nullptr || index->queuedWakes_.contains(entity)) {
            return false;
        }
        const auto evidence = index->sleepEvidence_.find(entity);
        if (evidence == index->sleepEvidence_.end() ||
            evidence->second.count_ < kCollisionSleepRestTicks ||
            std::any_of(
                evidence->second.supports_.begin(),
                evidence->second.supports_.end(),
                [index](IREntity::EntityId support) {
                    return index->queuedWakes_.contains(support);
                }
            )) {
            return false;
        }
        IREntity::EntityManager &entities = IREntity::getEntityManager();
        const IREntity::EntityRecord *record = entities.findRecord(entity);
        if (record == nullptr || record->archetypeNode == nullptr ||
            entities.getParent(entity) != IREntity::kNullEntity) {
            return false;
        }
        const auto &type = record->archetypeNode->type_;
        const IREntity::ComponentId staticTag =
            entities.findComponentType<IRComponents::C_Static>();
        const IREntity::ComponentId sleepingTag =
            entities.findComponentType<IRComponents::C_Sleeping>();
        const IREntity::ComponentId lambdas =
            entities.findComponentType<IRComponents::C_LambdaModifiers>();
        return (staticTag == IREntity::kNullComponent || !type.contains(staticTag)) &&
               (sleepingTag == IREntity::kNullComponent || !type.contains(sleepingTag)) &&
               (lambdas == IREntity::kNullComponent || !type.contains(lambdas)) &&
               type.contains(entities.getComponentType<IRComponents::C_CollisionResponse>()) &&
               type.contains(entities.getComponentType<IRComponents::C_ColliderMover>());
    }

    static void didApply(IREntity::EntityId entity) {
        IRComponents::C_ColliderIndex &index = IREntity::singleton<IRComponents::C_ColliderIndex>();
        const auto indexed =
            IREntity::getComponentOptional<IRComponents::C_ColliderIndexed>(entity);
        IR_ASSERT(indexed.has_value(), "Sleeping collider lacks index membership");
        const IRComponents::C_ColliderIndexed &membership = *indexed.value();
        index.grid_.insertStatic(ColliderIndex::detail::filedRecord(entity, membership));
        index.maxContactMagnitude_ =
            IRMath::max(index.maxContactMagnitude_, membership.filedContactMagnitude_);
        if ((membership.filedFlags_ & ColliderIndex::kListener) != 0u) {
            ++index.staticListenerCount_;
        }
        ColliderIndex::detail::addSleeperLayer(index, membership.filedLayer_);
        const auto evidence = index.sleepEvidence_.find(entity);
        if (evidence != index.sleepEvidence_.end()) {
            index.sleeperSupports_[entity] = evidence->second.supports_;
            for (IREntity::EntityId support : evidence->second.supports_) {
                index.supportSleepers_[support].push_back(entity);
            }
            index.sleepEvidence_.erase(evidence);
        }
        index.rebuildRequired_ = true;
        ColliderIndex::detail::noteContactChange(index, entity);
    }
};

inline bool sameSettings(
    const IRComponents::CollisionSleepEvidence &evidence,
    const IRComponents::C_CollisionResponse &response
) {
    return evidence.restitution_ == response.restitution_ &&
           evidence.friction_ == response.friction_ && evidence.restSpeed_ == response.restSpeed_ &&
           evidence.floorZ_ == response.floorZ_ && evidence.hasFloor_ == response.hasFloor_ &&
           evidence.restOnSupport_ == response.restOnSupport_;
}

inline bool sameCollider(
    const IRComponents::CollisionSleepEvidence &evidence,
    const IRComponents::C_ColliderIso3DAABB &collider,
    const IRComponents::C_CollisionLayer &layer
) {
    return evidence.collider_.halfExtents_ == collider.halfExtents_ &&
           evidence.collider_.centerOffset_ == collider.centerOffset_ &&
           evidence.layer_.layer_ == layer.layer_ &&
           evidence.layer_.collidesWithMask_ == layer.collidesWithMask_ &&
           evidence.layer_.isSolid_ == layer.isSolid_;
}

} // namespace detail

/// Records one completed response result, `interval` updates after the body's
/// previous one at the body's cadence. Returns true when the body has reached
/// the promotion threshold on this result. A support counts when it cannot
/// move: a settled static solid, or a body that is itself asleep.
inline bool observeRested(
    IREntity::EntityId entity,
    const IRComponents::C_LocalTransform &local,
    const IRComponents::C_WorldTransform &world,
    const IRComponents::C_Velocity3D &velocity,
    const IRComponents::C_ColliderIso3DAABB &collider,
    const IRComponents::C_CollisionLayer &layer,
    const IRComponents::C_CollisionResponse &response,
    std::span<IREntity::EntityId> supports,
    bool floorSupport,
    std::uint64_t tick,
    std::uint64_t interval = 1
) {
    IRComponents::C_ColliderIndex &index = IREntity::singleton<IRComponents::C_ColliderIndex>();
    const IRMath::vec3 speed = velocity.velocity_;
    const bool zeroFinite = speed == IRMath::vec3(0.0f) && std::isfinite(speed.x) &&
                            std::isfinite(speed.y) && std::isfinite(speed.z);
    IREntity::EntityManager &entities = IREntity::getEntityManager();
    const IREntity::EntityRecord *record = entities.findRecord(entity);
    const IREntity::ComponentId staticTag = entities.findComponentType<IRComponents::C_Static>();
    const IREntity::ComponentId sleepingTag =
        entities.findComponentType<IRComponents::C_Sleeping>();
    const IREntity::ComponentId lambdas =
        entities.findComponentType<IRComponents::C_LambdaModifiers>();
    const bool eligible =
        record != nullptr && record->archetypeNode != nullptr &&
        entities.getParent(entity) == IREntity::kNullEntity &&
        (staticTag == IREntity::kNullComponent ||
         !record->archetypeNode->type_.contains(staticTag)) &&
        (sleepingTag == IREntity::kNullComponent ||
         !record->archetypeNode->type_.contains(sleepingTag)) &&
        (lambdas == IREntity::kNullComponent || !record->archetypeNode->type_.contains(lambdas)) &&
        response.restOnSupport_ && response.resting_ && zeroFinite;
    if (!eligible) {
        index.sleepEvidence_.erase(entity);
        return false;
    }

    const IREntity::ComponentId settledTag = entities.findComponentType<IRComponents::C_Settled>();
    const bool hasUnreadySupport =
        std::any_of(supports.begin(), supports.end(), [&](IREntity::EntityId support) {
            const IREntity::EntityRecord *supportRecord = entities.findRecord(support);
            if (supportRecord == nullptr || supportRecord->archetypeNode == nullptr) {
                return true;
            }
            const auto &type = supportRecord->archetypeNode->type_;
            if (sleepingTag != IREntity::kNullComponent && type.contains(sleepingTag)) {
                return index.queuedWakes_.contains(support);
            }
            return staticTag == IREntity::kNullComponent ||
                   settledTag == IREntity::kNullComponent || !type.contains(staticTag) ||
                   !type.contains(settledTag);
        });
    if (hasUnreadySupport) {
        index.sleepEvidence_.erase(entity);
        return false;
    }
    std::sort(supports.begin(), supports.end());
    supports = supports.first(
        static_cast<std::size_t>(std::unique(supports.begin(), supports.end()) - supports.begin())
    );
    if (!floorSupport && supports.empty()) {
        index.sleepEvidence_.erase(entity);
        return false;
    }

    auto &evidence = index.sleepEvidence_[entity];
    const bool consecutive = evidence.count_ > 0 && evidence.lastTick_ + interval == tick &&
                             evidence.localTranslation_ == local.translation_ &&
                             evidence.worldTranslation_ == world.translation_ &&
                             detail::sameCollider(evidence, collider, layer) &&
                             detail::sameSettings(evidence, response) &&
                             evidence.floorSupport_ == floorSupport &&
                             std::equal(
                                 evidence.supports_.begin(),
                                 evidence.supports_.end(),
                                 supports.begin(),
                                 supports.end()
                             );
    evidence.count_ = consecutive ? evidence.count_ + 1u : 1u;
    evidence.lastTick_ = tick;
    evidence.interval_ = interval;
    evidence.localTranslation_ = local.translation_;
    evidence.worldTranslation_ = world.translation_;
    evidence.collider_ = collider;
    evidence.layer_ = layer;
    evidence.restitution_ = response.restitution_;
    evidence.friction_ = response.friction_;
    evidence.restSpeed_ = response.restSpeed_;
    evidence.floorZ_ = response.floorZ_;
    evidence.hasFloor_ = response.hasFloor_;
    evidence.restOnSupport_ = response.restOnSupport_;
    evidence.floorSupport_ = floorSupport;
    evidence.supports_.assign(supports.begin(), supports.end());
    return evidence.count_ == kCollisionSleepRestTicks;
}

inline std::size_t sleepRested(std::span<const IREntity::EntityId> entities) {
    IRComponents::C_ColliderIndex &index = IREntity::singleton<IRComponents::C_ColliderIndex>();
    IREntity::EntityManager &manager = IREntity::getEntityManager();
    std::size_t skipped = 0;
    for (IREntity::EntityId entity : entities) {
        entity &= IREntity::IR_ENTITY_ID_BITS;
        if (!detail::SleepAttachKeyOwner::canApply(entity)) {
            ++skipped;
            continue;
        }
        const auto world = IREntity::getComponentOptional<IRComponents::C_WorldTransform>(entity);
        const auto collider =
            IREntity::getComponentOptional<IRComponents::C_ColliderIso3DAABB>(entity);
        const auto layer = IREntity::getComponentOptional<IRComponents::C_CollisionLayer>(entity);
        if (!world || !collider || !layer) {
            ++skipped;
            continue;
        }
        IRPrefab::Spatial::ColliderRecord filed = ColliderIndex::detail::record(
            entity,
            *world.value(),
            *collider.value(),
            *layer.value(),
            ColliderIndex::detail::nodeFlags(manager.findRecord(entity)->archetypeNode) |
                ColliderIndex::kSleeper
        );
        std::vector<IRPrefab::Spatial::ColliderHit> touching;
        ColliderIndex::detail::queryColliders(
            index,
            IRPrefab::Spatial::ColliderHit{filed, IRMath::vec3(0.0f)},
            touching,
            ColliderIndex::kSolid,
            ColliderIndex::kResponseBody
        );
        auto evidence = index.sleepEvidence_.find(entity);
        IR_ASSERT(evidence != index.sleepEvidence_.end(), "Sleep promotion lacks rest evidence");
        bool hasUnreadySupport = false;
        for (const IRPrefab::Spatial::ColliderHit &hit : touching) {
            if (hit.record_.id_ == entity || (hit.record_.flags_ & ColliderIndex::kSolid) == 0u ||
                (hit.record_.flags_ & ColliderIndex::kResponseBody) != 0u ||
                !ColliderIndex::detail::boxesClosedOverlap(filed.box_, hit.record_.box_)) {
                continue;
            }
            const IREntity::EntityRecord *support = manager.findRecord(hit.record_.id_);
            const IREntity::ComponentId staticTag =
                manager.findComponentType<IRComponents::C_Static>();
            const IREntity::ComponentId settledTag =
                manager.findComponentType<IRComponents::C_Settled>();
            if (support != nullptr && support->archetypeNode != nullptr &&
                staticTag != IREntity::kNullComponent && settledTag != IREntity::kNullComponent &&
                support->archetypeNode->type_.contains(staticTag) &&
                support->archetypeNode->type_.contains(settledTag)) {
                evidence->second.supports_.push_back(hit.record_.id_);
            } else {
                hasUnreadySupport = true;
            }
        }
        std::sort(evidence->second.supports_.begin(), evidence->second.supports_.end());
        evidence->second.supports_.erase(
            std::unique(evidence->second.supports_.begin(), evidence->second.supports_.end()),
            evidence->second.supports_.end()
        );
        if (hasUnreadySupport ||
            (!evidence->second.floorSupport_ && evidence->second.supports_.empty())) {
            index.sleepEvidence_.erase(entity);
            ++skipped;
            continue;
        }
        detail::SleepAttachKeyOwner::request(entity, ColliderIndex::detail::membershipOf(filed));
    }
    return skipped;
}

inline void wake(IREntity::EntityId entity) {
    entity &= IREntity::IR_ENTITY_ID_BITS;
    detail::SleepAttachKeyOwner::cancel(entity);
    IRComponents::C_ColliderIndex *index =
        IREntity::singletonOrNull<IRComponents::C_ColliderIndex>();
    if (index == nullptr) {
        return;
    }
    index->sleepEvidence_.erase(entity);
    if (!index->queuedWakes_.insert(entity).second) {
        return;
    }
    ColliderIndex::detail::noteContactChange(*index, entity);

    const auto membership = IREntity::getComponentOptional<IRComponents::C_ColliderIndexed>(entity);
    if (membership && (membership.value()->filedFlags_ & ColliderIndex::kSleeper) != 0u) {
        const IRComponents::C_ColliderIndexed filed = *membership.value();
        const Spatial::ColliderGridRemoval removal{
            entity,
            Spatial::ColliderBox{filed.filedMin_, filed.filedMax_}
        };
        index->grid_.removeStatics(std::span<const Spatial::ColliderGridRemoval>(&removal, 1));
        if (ColliderIndex::detail::responseSolid(filed.filedFlags_)) {
            ColliderIndex::detail::removeStaticResponseSolid(*index, entity, filed.filedFlags_);
        }
        if ((filed.filedFlags_ & (ColliderIndex::kSleeper | ColliderIndex::kListener)) ==
            (ColliderIndex::kSleeper | ColliderIndex::kListener)) {
            IR_ASSERT(index->staticListenerCount_ > 0, "Sleeper listener count underflow");
            --index->staticListenerCount_;
        }
        ColliderIndex::detail::unlinkSleeper(*index, entity);
        membership.value()->filedFlags_ &= ~(ColliderIndex::kSleeper | ColliderIndex::kListener);
        // Whatever sleeps on this body loses its support.
        const auto dependents = index->supportSleepers_.find(entity);
        if (dependents != index->supportSleepers_.end()) {
            const std::vector<IREntity::EntityId> sleepers = dependents->second;
            for (IREntity::EntityId sleeper : sleepers) {
                wake(sleeper);
            }
        }
        const auto world = IREntity::getComponentOptional<IRComponents::C_WorldTransform>(entity);
        if (world) {
            IREntity::setComponentDeferred(
                entity,
                IRComponents::C_ColliderMover{
                    world.value()->translation_,
                    0u,
                    IRComponents::C_ColliderIndex::kNeverBuilt
                }
            );
        }
        IREntity::removeComponentDeferred<IRComponents::C_ColliderIndexed>(entity);
        IREntity::removeComponentDeferred<IRComponents::C_Sleeping>(entity);
        index->rebuildRequired_ = true;
    }
}

/// Wakes a sleeper that another body hit, the bodies it sleeps on, and
/// through `wake` whatever sleeps on any of them.
inline void wakePile(IREntity::EntityId entity) {
    IRComponents::C_ColliderIndex &index = IREntity::singleton<IRComponents::C_ColliderIndex>();
    std::vector<IREntity::EntityId> pile{entity & IREntity::IR_ENTITY_ID_BITS};
    for (std::size_t next = 0; next < pile.size(); ++next) {
        const auto supports = index.sleeperSupports_.find(pile[next]);
        if (supports == index.sleeperSupports_.end()) {
            continue;
        }
        for (IREntity::EntityId support : supports->second) {
            if (index.sleeperSupports_.contains(support) &&
                std::find(pile.begin(), pile.end(), support) == pile.end()) {
                pile.push_back(support);
            }
        }
    }
    for (IREntity::EntityId sleeper : pile) {
        wake(sleeper);
    }
}

inline bool isSleeping(IREntity::EntityId entity) {
    return IREntity::getComponentOptional<IRComponents::C_Sleeping>(entity).has_value();
}

/// Whether the colliders of cadence class `cls` take part in collision. They
/// do unless `setClassCollides` took the class out.
inline bool classCollides(IRSystem::CadenceClassId cls) {
    const IRComponents::C_ColliderIndex *index = ColliderIndex::indexOrNull();
    return index == nullptr || (index->disabledClasses_ & ColliderIndex::classBit(cls)) == 0u;
}

/// Switches the dispatches of one collision system off for the classes that
/// take no part in collision. A collision system calls it when it is created,
/// so `setClassCollides` may come before or after.
inline void applyClassCollides(IRSystem::SystemId system) {
    for (IRSystem::CadenceClassId cls = 1; cls < IRSystem::kCadenceClassCount; ++cls) {
        IRSystem::setSystemClassEnabled(system, cls, classCollides(cls));
    }
}

/// Takes cadence class `cls` (1 to 3) out of collision, or puts it back. The
/// awake colliders of a class that is out are in no partition: nothing is
/// tested against them, they are not resolved, and a listener among them keeps
/// the event it last had. A static or sleeping collider is filed whatever its
/// class.
inline void setClassCollides(IRSystem::CadenceClassId cls, bool collides) {
    IR_ASSERT(
        cls != IRSystem::kDefaultCadenceClass && cls < IRSystem::kCadenceClassCount,
        "setClassCollides: class {} is not settable. Class 0 always collides; classes are 0 to {}.",
        cls,
        IRSystem::kCadenceClassCount - 1
    );
    IRComponents::C_ColliderIndex &index = IREntity::singleton<IRComponents::C_ColliderIndex>();
    const std::uint8_t bit = ColliderIndex::classBit(cls);
    index.disabledClasses_ = static_cast<std::uint8_t>(
        collides ? index.disabledClasses_ & ~bit : index.disabledClasses_ | bit
    );
    for (const IRSystem::SystemName name :
         {IRSystem::COLLISION_NOTE_PLATFORM, IRSystem::COLLISION_RESPONSE}) {
        const IRSystem::SystemId system = IRSystem::findSystem(name);
        if (system != IRSystem::kNullSystemId) {
            applyClassCollides(system);
        }
    }
}

inline void drainWakes() {
    IRComponents::C_ColliderIndex *index =
        IREntity::singletonOrNull<IRComponents::C_ColliderIndex>();
    if (index == nullptr) {
        return;
    }
    std::vector<IREntity::EntityId> completed;
    for (IREntity::EntityId entity : index->queuedWakes_) {
        if (isSleeping(entity)) {
            continue;
        }
        ColliderIndex::detail::unlinkSleeper(*index, entity);
        if (const auto response =
                IREntity::getComponentOptional<IRComponents::C_CollisionResponse>(entity)) {
            response.value()->resting_ = false;
        }
        index->rebuildRequired_ = true;
        // Only now is the body awake to a contact that was held for it.
        ColliderIndex::detail::noteContactChange(*index, entity);
        completed.push_back(entity);
    }
    for (IREntity::EntityId entity : completed) {
        index->queuedWakes_.erase(entity);
    }
}

} // namespace IRPrefab::Collision

#endif /* IR_PREFAB_COLLIDER_INDEX_H */
