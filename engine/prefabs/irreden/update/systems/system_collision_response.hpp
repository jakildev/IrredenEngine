#ifndef SYSTEM_COLLISION_RESPONSE_H
#define SYSTEM_COLLISION_RESPONSE_H

#include <irreden/ir_entity.hpp>
#include <irreden/ir_job.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_profile.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_time.hpp>
#include <irreden/math/physics.hpp>

#include <irreden/entity/components/component_local_transform.hpp>
#include <irreden/entity/components/component_world_transform.hpp>
#include <irreden/system/cadence_class_tags.hpp>
#include <irreden/system/components/component_static.hpp>
#include <irreden/update/body_contact_solver.hpp>
#include <irreden/update/collider_index.hpp>
#include <irreden/update/collision_tolerance.hpp>
#include <irreden/update/components/component_collider_iso3d_aabb.hpp>
#include <irreden/update/components/component_collision_layer.hpp>
#include <irreden/update/components/component_collision_response.hpp>
#include <irreden/update/components/component_contact_buffer.hpp>
#include <irreden/update/components/component_velocity_3d.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <limits>
#include <span>
#include <utility>
#include <vector>

using namespace IRComponents;
using namespace IRMath;

namespace IRSystem {

namespace detail {

// A solid collider's world box for one tick. `magnitude_` is the largest
// |component| of its translation plus those of its centerOffset_ and
// halfExtents_, the scale its faces were rounded at.
struct CollisionSolid {
    vec3 min_;
    vec3 max_;
    std::uint32_t layer_;
    float magnitude_;
    IREntity::EntityId entity_ = IREntity::kNullEntity;
    std::uint32_t flags_ = 0u;
};

// One solid in the body's center space: the body's translation overlaps the
// solid exactly when it lies inside (eMin_, eMax_) on every axis.
struct CollisionCandidate {
    vec3 eMin_;
    vec3 eMax_;
    float tol_;
    const CollisionSolid *solid_;
};

struct ResolvedCollisionContact {
    IREntity::EntityId solid_;
    std::uint32_t solidLayer_;
    std::uint32_t solidFlags_;
    int axis_;
    int sign_;
};

inline bool wakesSleeper(
    const IRPrefab::Spatial::ColliderHit &query, const IRPrefab::Spatial::ColliderRecord &sleeper
) {
    if ((sleeper.flags_ & IRPrefab::ColliderIndex::kSleeper) == 0u) {
        return false;
    }
    const IRPrefab::Spatial::ColliderBox start{
        query.record_.box_.min_ - query.displacement_,
        query.record_.box_.max_ - query.displacement_
    };
    if (IRPrefab::ColliderIndex::detail::boxesOpenOverlap(start, sleeper.box_)) {
        return true;
    }
    if (query.displacement_ == vec3(0.0f)) {
        return false;
    }
    const IRMath::SweptAabbHit hit = IRMath::sweptAabbHit(
        query.record_.box_.min_,
        query.record_.box_.max_,
        sleeper.box_.min_,
        sleeper.box_.max_,
        query.displacement_
    );
    return hit.hit_ && hit.axis_ != IRMath::kSweptAabbNoAxis;
}

// Where an id starts probing in an open-addressed table of `slots`, a power of
// two above one. Multiplicative hash, its top bits: bodies spawned a fixed
// number of ids apart would share their low bits.
inline std::size_t bodyHomeSlot(IREntity::EntityId entity, std::size_t slots) {
    const std::uint64_t mixed = static_cast<std::uint64_t>(entity) * 0x9e3779b97f4a7c15ull;
    return static_cast<std::size_t>(mixed >> (64 - std::countr_zero(slots)));
}

// A map from a collider's entity id to its record in an array: open addressing
// with linear probing, at most half full. Sized by the entities it holds,
// never by their ids, which only ever grow.
class BodyRecordTable {
  public:
    // Empties the table and makes room for `entities` inserts, keeping its
    // allocation.
    void reset(std::size_t entities) {
        slots_.assign(entities == 0u ? 0u : std::bit_ceil(2u * entities), Slot{});
    }

    void insert(IREntity::EntityId entity, std::uint32_t record) {
        std::size_t slot = bodyHomeSlot(entity, slots_.size());
        while (slots_[slot].entity_ != IREntity::kNullEntity) {
            slot = (slot + 1u) & (slots_.size() - 1u);
        }
        slots_[slot] = Slot{entity, record};
    }

    // Null when the entity has no record.
    const std::uint32_t *find(IREntity::EntityId entity) const {
        if (slots_.empty()) {
            return nullptr;
        }
        std::size_t slot = bodyHomeSlot(entity, slots_.size());
        while (slots_[slot].entity_ != IREntity::kNullEntity) {
            if (slots_[slot].entity_ == entity) {
                return &slots_[slot].record_;
            }
            slot = (slot + 1u) & (slots_.size() - 1u);
        }
        return nullptr;
    }

    std::size_t size() const {
        return slots_.size();
    }

  private:
    struct Slot {
        IREntity::EntityId entity_ = IREntity::kNullEntity;
        std::uint32_t record_ = 0;
    };

    std::vector<Slot> slots_;
};

// The distinct neighbors one update's batch has reached, noted from any
// executor. The table is open-addressed with linear probing and at most half
// full, and an id never leaves it before the next `reset`, so a probe that
// meets its own id or claims an empty slot has the only entry for that id.
// The storage is plain and only `note` reaches it atomically, so outside a
// dispatch the set copies and moves like the vectors it holds.
class BodyNeighborSet {
  public:
    // Empties the set and makes room for `bound` distinct neighbors. Main
    // thread, outside a dispatch. The only call that allocates.
    void reset(std::size_t bound) {
        for (std::size_t index = 0; index < size(); ++index) {
            slots_[usedSlots_[index]] = IREntity::kNullEntity;
        }
        count_ = 0u;
        if (bound > usedSlots_.size()) {
            const std::size_t room = std::bit_ceil(bound);
            usedSlots_.assign(room, 0u);
            slots_.assign(2u * room, IREntity::kNullEntity);
        }
    }

    // True for the one call that adds the neighbor, false when the set already
    // holds it. Safe from every executor of one dispatch.
    bool note(IREntity::EntityId entity) {
        IR_ASSERT(!slots_.empty(), "Body neighbor noted in a set with no room");
        std::size_t slot = bodyHomeSlot(entity, slots_.size());
        for (;;) {
            const std::atomic_ref<IREntity::EntityId> stored{slots_[slot]};
            IREntity::EntityId held = stored.load(std::memory_order_relaxed);
            if (held == IREntity::kNullEntity &&
                stored.compare_exchange_strong(held, entity, std::memory_order_relaxed)) {
                break;
            }
            if (held == entity) {
                return false;
            }
            slot = (slot + 1u) & (slots_.size() - 1u);
        }
        const std::uint32_t index =
            std::atomic_ref<std::uint32_t>{count_}.fetch_add(1u, std::memory_order_relaxed);
        IR_ASSERT(index < usedSlots_.size(), "More body neighbors than the batch made room for");
        usedSlots_[index] = static_cast<std::uint32_t>(slot);
        return true;
    }

    // How many neighbors the set holds. Valid once the dispatch that notes into
    // it has joined. A move leaves the source its count but no room, which
    // reads as empty.
    std::size_t size() const {
        return IRMath::min<std::size_t>(count_, usedSlots_.size());
    }

    std::size_t capacity() const {
        return usedSlots_.size();
    }

  private:
    std::vector<IREntity::EntityId> slots_;
    std::vector<std::uint32_t> usedSlots_;
    std::uint32_t count_ = 0u;
};

// Appends `id`, dropping duplicates before the list would grow, so its
// capacity follows the distinct ids and not the appends.
inline void appendDistinct(std::vector<IREntity::EntityId> &ids, IREntity::EntityId id) {
    if (ids.size() == ids.capacity()) {
        std::sort(ids.begin(), ids.end());
        ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
        ids.reserve(2u * ids.size() + 16u);
    }
    ids.push_back(id);
}

// The sleepers one update's bodies can reach, and a mark per executor for each
// one it has listed. The main thread admits sleepers between dispatches, so a
// list reserved for all of them holds an executor's wakes however many bodies hit
// the same sleeper. Marks last until the update ends, across its dispatches.
class SleeperWakes {
  public:
    using Marks = std::vector<std::uint8_t>;

    // Forgets every sleeper, keeping the allocations.
    void reset(std::size_t executors) {
        sleepers_.clear();
        records_.reset(0u);
        if (marksByWorker_.size() < executors) {
            marksByWorker_.resize(executors);
        }
        for (Marks &marks : marksByWorker_) {
            marks.clear();
        }
    }

    // Keeps the sleepers and marks of the update's earlier dispatches.
    void admit(std::span<const IREntity::EntityId> sleepers) {
        const auto known = static_cast<std::ptrdiff_t>(sleepers_.size());
        std::copy_if(
            sleepers.begin(),
            sleepers.end(),
            std::back_inserter(sleepers_),
            [this](IREntity::EntityId id) { return records_.find(id) == nullptr; }
        );
        std::sort(sleepers_.begin() + known, sleepers_.end());
        sleepers_.erase(std::unique(sleepers_.begin() + known, sleepers_.end()), sleepers_.end());
        if (sleepers_.size() == static_cast<std::size_t>(known)) {
            return;
        }
        records_.reset(sleepers_.size());
        for (std::uint32_t record = 0; record < sleepers_.size(); ++record) {
            records_.insert(sleepers_[record], record);
        }
        for (Marks &marks : marksByWorker_) {
            marks.resize(sleepers_.size(), 0u);
        }
    }

    Marks &marksOf(std::size_t worker) {
        return marksByWorker_[worker];
    }

    // Appends `sleeper` to an executor's list on that executor's first hit of it
    // in the update. The mark alone decides and the list is never read, so an
    // entry removed from it does not come back, and a hit costs the same however
    // long the list is. A sleeper never admitted is appended every time.
    void
    list(IREntity::EntityId sleeper, Marks &marks, std::vector<IREntity::EntityId> &ids) const {
        if (const std::uint32_t *record = records_.find(sleeper); record != nullptr) {
            if (marks[*record] != 0u) {
                return;
            }
            marks[*record] = 1u;
        }
        ids.push_back(sleeper);
    }

    std::size_t sleeperCount() const {
        return sleepers_.size();
    }

  private:
    std::vector<IREntity::EntityId> sleepers_;
    BodyRecordTable records_;
    std::vector<Marks> marksByWorker_;
};

inline CollisionSolid makeCollisionSolid(
    vec3 translation,
    const C_ColliderIso3DAABB &collider,
    std::uint32_t layer,
    IREntity::EntityId entity = IREntity::kNullEntity,
    std::uint32_t flags = 0u
) {
    const vec3 center = translation + collider.centerOffset_;
    return CollisionSolid{
        center - collider.halfExtents_,
        center + collider.halfExtents_,
        layer,
        maxAbsComponent(translation) + maxAbsComponent(collider.centerOffset_) +
            maxAbsComponent(collider.halfExtents_),
        entity,
        flags
    };
}

inline CollisionSolid makeCollisionSolid(const IRPrefab::Spatial::ColliderRecord &record) {
    return CollisionSolid{
        record.box_.min_,
        record.box_.max_,
        record.layer_,
        record.contactMagnitude_,
        record.id_,
        record.flags_
    };
}

// Open interval shrunk by `tol`: touching, or overlapping by less than the
// rounding allowance, is not overlapping.
inline bool overlapsOpenWithin(float value, float eMin, float eMax, float tol) {
    return value > eMin + tol && value < eMax - tol;
}

// Candidates found at a time once a body has more than its scratch holds.
inline constexpr std::size_t kOverflowBlockSize = 16u;

// One body's motion over a tick, before any axis resolves. A solid can stop the
// body when the sweep reaches it and it does not hold the sweep start.
struct CollisionSweep {
    vec3 start_;
    // The body's box over the whole sweep, in world space.
    vec3 boxMin_;
    vec3 boxMax_;
    vec3 nearOffset_;
    vec3 farOffset_;
    float bodyMagnitude_;
    float tolUlps_;
    std::uint32_t mask_;

    float tolerance(const CollisionSolid &solid) const {
        return collisionContactTolerance(IRMath::max(bodyMagnitude_, solid.magnitude_), tolUlps_);
    }

    bool reaches(const CollisionSolid &solid, float tol) const {
        // A clamp can leave the body up to `tol` outside its swept bounds, and
        // this world-space test rounds differently from the center-space faces
        // by under `tol`: pad 3 * tol so the reject never drops a face the
        // axis passes would admit.
        const float pad = 3.0f * tol;
        return !(
            boxMax_.x + pad < solid.min_.x || boxMin_.x - pad > solid.max_.x ||
            boxMax_.y + pad < solid.min_.y || boxMin_.y - pad > solid.max_.y ||
            boxMax_.z + pad < solid.min_.z || boxMin_.z - pad > solid.max_.z
        );
    }

    CollisionCandidate candidate(const CollisionSolid &solid, float tol) const {
        return CollisionCandidate{solid.min_ - nearOffset_, solid.max_ - farOffset_, tol, &solid};
    }

    bool startsInside(const CollisionCandidate &candidate) const {
        return overlapsOpenWithin(start_.x, candidate.eMin_.x, candidate.eMax_.x, candidate.tol_) &&
               overlapsOpenWithin(start_.y, candidate.eMin_.y, candidate.eMax_.y, candidate.tol_) &&
               overlapsOpenWithin(start_.z, candidate.eMin_.z, candidate.eMax_.z, candidate.tol_);
    }

    // Fills `block` with the next candidates of `rest`, in order, and drops
    // from `rest` every solid it looked at. Returns the part it filled, empty
    // when `rest` held no more candidates.
    std::span<const CollisionCandidate>
    takeBlock(std::span<const CollisionSolid> &rest, std::span<CollisionCandidate> block) const {
        std::size_t filled = 0;
        while (!rest.empty() && filled < block.size()) {
            const CollisionSolid &solid = rest.front();
            rest = rest.subspan(1u);
            if ((mask_ & solid.layer_) == 0u) {
                continue;
            }
            const float tol = tolerance(solid);
            if (!reaches(solid, tol)) {
                continue;
            }
            block[filled] = candidate(solid, tol);
            if (!startsInside(block[filled])) {
                ++filled;
            }
        }
        return block.first(filled);
    }
};

// The contact response on axis `a`. `intoSign` is the sign of motion into
// the face that stopped the body.
inline void
applyCollisionContact(vec3 &velocity, C_CollisionResponse &response, int a, float intoSign) {
    const float approachSpeed = velocity[a] * intoSign;
    if (approachSpeed <= 0.0f) {
        return;
    }
    const int b = (a + 1) % 3;
    const int c = (a + 2) % 3;
    const float keep = 1.0f - response.friction_;
    float tangentB = velocity[b] * keep;
    float tangentC = velocity[c] * keep;
    // Up is -z, so a support face is one met while moving +z.
    const bool support = a == 2 && intoSign > 0.0f;
    if (response.restOnSupport_ && support && approachSpeed < response.restSpeed_) {
        velocity[a] = 0.0f;
        if (IRMath::length(vec2(tangentB, tangentC)) < response.restSpeed_) {
            tangentB = 0.0f;
            tangentC = 0.0f;
        }
        response.resting_ = true;
    } else {
        velocity[a] = -response.restitution_ * velocity[a];
    }
    velocity[b] = tangentB;
    velocity[c] = tangentC;
}

// Resolves one body against `solids` and its floor plane for one tick.
//
// `translation` is the body's integrated world translation on entry and its
// resolved one on exit; `velocity` is the velocity that produced it. The
// sweep starts at `translation - velocity * dt`, the previous resolved
// position up to rounding, so no velocity writer may run between the
// integration and this call.
//
// Axes resolve in the order z, x, y. On each, the body moves to its
// integrated coordinate unless it meets the nearest solid face it overlaps on
// the other two axes, where it stops exactly on the face. Overlap uses open
// intervals widened by the contact tolerance, which only decides which faces
// count: the stop is the face itself, never an offset from it, so a resting
// body's translation is bit-identical from tick to tick. A solid the body
// already overlaps at the sweep start is ignored for the tick, and sets
// `startsInside`.
//
// `scratch` is cleared on entry and never grown: candidates past its capacity
// are found again on each pass, so its capacity sets the cost of a dense sweep
// and never the outcome.
inline void resolveCollisionBody(
    vec3 &translation,
    vec3 &velocity,
    C_CollisionResponse &response,
    const C_ColliderIso3DAABB &collider,
    const C_CollisionLayer &layer,
    std::span<const CollisionSolid> solids,
    float dt,
    float tolUlps,
    std::vector<CollisionCandidate> &scratch,
    std::vector<ResolvedCollisionContact> *resolvedContacts = nullptr,
    bool *startsInside = nullptr,
    bool *hasAwakeContact = nullptr,
    bool omitAwakeContacts = false
) {
    scratch.clear();
    if (startsInside != nullptr) {
        *startsInside = false;
    }
    if (resolvedContacts != nullptr) {
        resolvedContacts->clear();
    }
    if (hasAwakeContact != nullptr) {
        *hasAwakeContact = false;
    }
    response.resting_ = false;

    const vec3 end = translation;
    const vec3 start = end - velocity * vec3(dt);
    const vec3 nearOffset = collider.centerOffset_ + collider.halfExtents_;
    const vec3 farOffset = collider.centerOffset_ - collider.halfExtents_;
    const float floorTarget = response.floorZ_ - nearOffset.z;

    vec3 sweptMin = IRMath::min(start, end);
    const vec3 sweptMax = IRMath::max(start, end);
    if (response.hasFloor_) {
        sweptMin.z = IRMath::min(sweptMin.z, floorTarget);
    }
    const CollisionSweep sweep{
        start,
        sweptMin + farOffset,
        sweptMax + nearOffset,
        nearOffset,
        farOffset,
        IRMath::max(maxAbsComponent(start), maxAbsComponent(end)) +
            maxAbsComponent(collider.centerOffset_) + maxAbsComponent(collider.halfExtents_),
        tolUlps,
        layer.collidesWithMask_
    };

    // From the first candidate `scratch` had no room for.
    std::span<const CollisionSolid> uncached;
    std::array<CollisionCandidate, kOverflowBlockSize> overflow;
    if (layer.isSolid_) {
        for (std::size_t i = 0; i < solids.size(); ++i) {
            const CollisionSolid &solid = solids[i];
            if ((sweep.mask_ & solid.layer_) == 0u) {
                continue;
            }
            const float tol = sweep.tolerance(solid);
            if (!sweep.reaches(solid, tol)) {
                continue;
            }
            const CollisionCandidate candidate = sweep.candidate(solid, tol);
            if (sweep.startsInside(candidate)) {
                if (startsInside != nullptr) {
                    *startsInside = true;
                }
                continue;
            }
            if (scratch.size() < scratch.capacity()) {
                scratch.push_back(candidate);
            } else if (uncached.empty()) {
                uncached = solids.subspan(i);
            }
        }
    }

    constexpr int kAxisOrder[3] = {2, 0, 1};
    vec3 position = start;
    for (const int a : kAxisOrder) {
        const int b = (a + 1) % 3;
        const int c = (a + 2) % 3;
        float target = end[a];
        float intoSign = 0.0f;
        if (end[a] != start[a]) {
            const bool movingPositive = end[a] > start[a];
            std::span<const CollisionSolid> rest = uncached;
            std::span<const CollisionCandidate> block = scratch;
            while (true) {
                for (const CollisionCandidate &candidate : block) {
                    if (!overlapsOpenWithin(
                            position[b],
                            candidate.eMin_[b],
                            candidate.eMax_[b],
                            candidate.tol_
                        ) ||
                        !overlapsOpenWithin(
                            position[c],
                            candidate.eMin_[c],
                            candidate.eMax_[c],
                            candidate.tol_
                        )) {
                        continue;
                    }
                    if (movingPositive) {
                        const float face = candidate.eMin_[a];
                        if (face >= position[a] - candidate.tol_ && face <= target) {
                            target = face;
                            intoSign = 1.0f;
                        }
                    } else {
                        const float face = candidate.eMax_[a];
                        if (face <= position[a] + candidate.tol_ && face >= target) {
                            target = face;
                            intoSign = -1.0f;
                        }
                    }
                }
                if (rest.empty()) {
                    break;
                }
                block = sweep.takeBlock(rest, overflow);
            }
        }
        if (a == 2 && response.hasFloor_ && target > floorTarget) {
            target = floorTarget;
            intoSign = 1.0f;
        }
        if (intoSign != 0.0f) {
            if (resolvedContacts != nullptr) {
                const bool movingPositive = intoSign > 0.0f;
                std::span<const CollisionSolid> rest = uncached;
                std::span<const CollisionCandidate> block = scratch;
                while (true) {
                    for (const CollisionCandidate &candidate : block) {
                        const float face = movingPositive ? candidate.eMin_[a] : candidate.eMax_[a];
                        if (face != target ||
                            !overlapsOpenWithin(
                                position[b],
                                candidate.eMin_[b],
                                candidate.eMax_[b],
                                candidate.tol_
                            ) ||
                            !overlapsOpenWithin(
                                position[c],
                                candidate.eMin_[c],
                                candidate.eMax_[c],
                                candidate.tol_
                            ) ||
                            candidate.solid_->entity_ == IREntity::kNullEntity) {
                            continue;
                        }
                        const bool awake =
                            (candidate.solid_->flags_ & IRPrefab::ColliderIndex::kAwake) != 0u;
                        if (awake && hasAwakeContact != nullptr) {
                            *hasAwakeContact = true;
                        }
                        if (awake && omitAwakeContacts) {
                            continue;
                        }
                        resolvedContacts->push_back(
                            ResolvedCollisionContact{
                                candidate.solid_->entity_,
                                candidate.solid_->layer_,
                                candidate.solid_->flags_,
                                a,
                                intoSign > 0.0f ? -1 : 1
                            }
                        );
                    }
                    if (rest.empty()) {
                        break;
                    }
                    block = sweep.takeBlock(rest, overflow);
                }
            }
            applyCollisionContact(velocity, response, a, intoSign);
        }
        position[a] = target;
    }
    translation = position;
}

} // namespace detail

// Bounces, slides and rests moving bodies on solid AABB colliders and on each
// body's optional floor plane.
//
// A body carries C_LocalTransform, C_WorldTransform, C_Velocity3D,
// C_ColliderIso3DAABB, C_CollisionLayer and C_CollisionResponse, and is a
// root entity: its velocity and translation delta are taken as world-space.
// A solid is any entity with C_WorldTransform, C_ColliderIso3DAABB and a solid
// C_CollisionLayer that does not carry C_CollisionResponse, taken from the
// current-tick collider index. A solid body responds to a solid when its own
// collidesWithMask_ includes the solid's layer; the solid's mask is never
// read. A non-solid body responds only to its floor.
//
// Place after VELOCITY_3D and PROPAGATE_TRANSFORM (and after
// COLLISION_NOTE_PLATFORM when registered), with no C_Velocity3D writer in
// between: the sweep start is recovered from this tick's velocity.
//
// A body of a cadence class (docs/design/cadence-classes.md) is resolved in the
// updates its class is due in, over the interval VELOCITY_3D integrated it by.
// Class 0 is dispatched first in every update and starts it; the dispatch of
// the update's last class ends it, so sleep, wakes and contacts are settled
// once for the bodies of every class.
//
// `rows_` and `pairs_` count one update's work, read after it through
// getSystemParams (docs/design/collision-broad-phase.md, "The measurement
// slice"). `rows_` is each response body dispatched; `pairs_` is each nearby
// indexed solid passed to narrow phase.
//
// A body that also carries C_BodyContactResponse responds to the other bodies
// that do. Its row is only resolved against solids during the dispatch; the
// end of the update then resolves the bodies of every due class against each
// other and writes them (docs/design/collision-body-response.md).
// `bodyContacts()` counts that work, which is zero while no opted-in body is
// due.
template <> struct System<COLLISION_RESPONSE> {
    static constexpr Concurrency kConcurrency = Concurrency::PARALLEL_FOR;
    static constexpr bool kCadenceClassed = true;
    // Sleep leaves a settled scene few awake rows, each in contact, so a chunk
    // pays for its worker at half the default row count.
    static constexpr int kGrainSize = 256;
    static constexpr std::size_t kMaxDirectSolidLimit =
        IRPrefab::ColliderIndex::kMaxDirectResponseSolids;

    // Which mover partitions a body's query for solids skips.
    static constexpr std::uint32_t kQueryRequired = IRPrefab::ColliderIndex::kSolid;
    static constexpr std::uint32_t kQueryExcluded = IRPrefab::ColliderIndex::kResponseBody;
    // No mover is a sleeper, so a query that requires these reads the statics
    // alone.
    static constexpr std::uint32_t kSleeperRequired = IRPrefab::ColliderIndex::kSolid |
                                                      IRPrefab::ColliderIndex::kSleeper |
                                                      IRPrefab::ColliderIndex::kBodyContact;

    // One executor's counts, padded to its own cache line.
    struct alignas(64) WorkerCounts {
        // The most hits one query of the dispatch for resting bodies holds;
        // `peakHits_` covers the queries for solids.
        std::size_t peakBodyHits_ = 0;
        std::uint64_t rows_ = 0;
        std::uint64_t pairs_ = 0;
        std::uint64_t queriedCandidates_ = 0;
        // The most hits one query of the dispatch returns.
        std::size_t peakHits_ = 0;
    };

    // One archetype node the dispatch visits, its columns resolved on the main
    // thread for the workers that prepare its queries.
    struct QueryNode {
        const IREntity::ArchetypeNode *node_;
        const std::vector<C_WorldTransform> *transforms_;
        const std::vector<C_Velocity3D> *velocities_;
        const std::vector<C_ColliderIso3DAABB> *colliders_;
        const std::vector<C_CollisionLayer> *layers_;
        const std::vector<C_CollisionResponse> *responses_;
    };

    struct SleepResult {
        IREntity::EntityId entity_;
        C_LocalTransform local_;
        C_WorldTransform world_;
        C_Velocity3D velocity_;
        C_ColliderIso3DAABB collider_;
        C_CollisionLayer layer_;
        C_CollisionResponse response_;
        std::size_t supportOffset_ = 0;
        std::size_t supportCount_ = 0;
        bool floorSupport_ = false;
        CadenceClassId class_ = kDefaultCadenceClass;
    };

    // A run of one worker's solid contacts.
    struct ContactRange {
        std::size_t worker_ = 0;
        std::size_t offset_ = 0;
        std::size_t count_ = 0;
    };

    // One body of the body-contact batch. The pointers are its own columns, or
    // the components of a body no row brought in, and hold from the row tick to
    // the end of the update: no structural change runs in between.
    struct BodyRow {
        IREntity::EntityId entity_ = IREntity::kNullEntity;
        C_LocalTransform *local_ = nullptr;
        C_WorldTransform *world_ = nullptr;
        C_Velocity3D *velocity_ = nullptr;
        C_CollisionResponse *response_ = nullptr;
        C_ColliderIso3DAABB collider_{};
        C_CollisionLayer layer_{};
        std::uint32_t flags_ = 0u;
        // The time its class's dispatch covers.
        float deltaTime_ = 0.0f;
        bool sleeping_ = false;
        ContactRange contacts_{};
        IRPrefab::Collision::ContactBody body_{};
    };

    // A body near the batch that no dispatch of this update visits, with its
    // index record's flags.
    struct BodyNeighbor {
        IREntity::EntityId entity_;
        std::uint32_t flags_;
    };

    // The opted-in bodies of one cadence class where they stand between two of
    // its dispatches. The index holds them where they were integrated to, before
    // the response moved them.
    struct StandingBodies {
        IRPrefab::Spatial::ColliderGrid grid_;
        // The partition filing the grid was made from.
        std::uint64_t filing_ = 0;
        // Not due this update, with bodies in it.
        bool standing_ = false;
    };

    // What every executor's scratch already holds before a dispatch.
    struct PreparedScratch {
        // The hits, and solids, of one query for solids.
        std::size_t solidHits_ = 0;
        // The hits of one query for resting bodies.
        std::size_t bodyHits_ = 0;
        // Whether a query for resting bodies could hold more than that.
        bool bodiesMayOutgrow_ = false;
    };

    // Assert builds check every body's row against its index record, so they
    // fill the body lookup whether or not a contact is delivered.
#ifdef IR_RELEASE
    static constexpr bool kCheckBodyRows = false;
#else
    static constexpr bool kCheckBodyRows = true;
#endif

    float contactTolUlps_ = kCollisionContactTolUlps;
    // The time the dispatch sweeps its bodies over, and the class it is for.
    float deltaTime_ = 0.0f;
    CadenceClassId class_ = kDefaultCadenceClass;
    std::uint64_t rows_ = 0;
    std::uint64_t pairs_ = 0;
    std::uint64_t queriedCandidates_ = 0;
    C_ColliderIndex *index_ = nullptr;
    C_ContactBuffer *contactBuffer_ = nullptr;
    // A contact is collected only when a buffer exists and some indexed
    // collider listens; a record is only ever written for a listening side.
    bool deliverContacts_ = false;
    std::size_t solidCount_ = 0;
    std::size_t directSolidLimit_ = kMaxDirectSolidLimit;
    std::vector<detail::CollisionSolid> directSolids_;
    // Query and narrow-phase scratch per executor, indexed by IRJob::workerId()
    // (0 = main thread). Capacity is retained between updates.
    std::vector<std::vector<detail::CollisionCandidate>> candidatesByWorker_;
    std::vector<std::vector<IRPrefab::Spatial::ColliderHit>> hitsByWorker_;
    std::vector<std::vector<detail::CollisionSolid>> solidsByWorker_;
    std::vector<std::vector<detail::ResolvedCollisionContact>> contactsByWorker_;
    std::vector<std::vector<ContactRecord>> contactRecordsByWorker_;
    std::vector<std::vector<SleepResult>> sleepResultsByWorker_;
    std::vector<std::vector<IREntity::EntityId>> sleepSupportsByWorker_;
    // The sleepers each executor woke this update, written by the system alone
    // from the start of the update to its end, which wakes every id then listed.
    // The row ticks never read a list: an edit between hooks changes what the end
    // wakes and nothing else.
    std::vector<std::vector<IREntity::EntityId>> wakeIdsByWorker_;
    std::vector<std::vector<IREntity::EntityId>> reachableSleepersByWorker_;
    detail::SleeperWakes sleeperWakes_;
    std::vector<WorkerCounts> countsByWorker_;
    std::vector<QueryNode> queryNodes_;
    std::vector<int> queryNodeLengths_;
    std::vector<IRJob::RowChunk> queryChunks_;
    // A query costs about a microsecond, far more than the row work the
    // default tuning is sized for.
    IRJob::ParallelTuning queryTuning_{
        .minItemsToParallelize_ = 512, .minChunk_ = 128, .tasksPerWorker_ = 4
    };
    detail::BodyRecordTable bodyRecords_;
    bool useDirectSolids_ = false;
    bool resolveBodies_ = false;
    std::vector<std::vector<BodyRow>> bodyRowsByWorker_;
    std::vector<std::vector<detail::ResolvedCollisionContact>> bodySolidContactsByWorker_;
    std::vector<std::vector<BodyNeighbor>> bodyNeighborsByWorker_;
    std::vector<BodyRow> bodyRows_;
    std::vector<BodyNeighbor> bodyNeighbors_;
    // Entry c - 1 is cadence class c.
    std::array<StandingBodies, kCadenceClassCount - 1> standingBodies_;
    std::vector<IRPrefab::Collision::ContactBody> bodies_;
    // Pairs of bodies where the second holds the first up, sorted.
    std::vector<std::pair<std::uint32_t, IREntity::EntityId>> bodySupports_;
    std::vector<IREntity::EntityId> bodyWakes_;
    IRPrefab::Collision::BodyContactSolver bodySolver_;
    // Admits each neighbor to one executor's list, however many bodies reach it.
    // Last, so the members above keep their places in an aggregate initializer.
    detail::BodyNeighborSet admittedNeighbors_{};

    void beginTick() {
        IR_PROFILE_FUNCTION(IR_PROFILER_COLOR_UPDATE);
        deltaTime_ = static_cast<float>(classDeltaTime(COLLISION_RESPONSE));
        class_ = dispatchClass(COLLISION_RESPONSE);
        if (class_ == kDefaultCadenceClass) {
            beginUpdate();
        }
        if (deliverContacts_ || kCheckBodyRows || resolveBodies_) {
            fillBodyRecords();
        }
        prepareQueries();
    }

    // What every class's dispatch of the update reads and adds to.
    void beginUpdate() {
        rows_ = 0;
        pairs_ = 0;
        queriedCandidates_ = 0;
        IRPrefab::ColliderIndex::build();
        index_ = &IREntity::singleton<C_ColliderIndex>();
        contactBuffer_ = IREntity::singletonOrNull<C_ContactBuffer>();
        deliverContacts_ = contactBuffer_ != nullptr && index_->listenerCount_ > 0u;
        solidCount_ = index_->solidCount_;
        IR_ASSERT(
            directSolidLimit_ <= kMaxDirectSolidLimit,
            "Collision response direct-solid limit exceeds its fixed maximum"
        );
        directSolids_.clear();
        useDirectSolids_ = solidCount_ <= directSolidLimit_;
        if (useDirectSolids_) {
            IR_ASSERT(
                index_->responseSolids_.size() == solidCount_,
                "Collision response direct-solid list differs from its count"
            );
            directSolids_.reserve(solidCount_);
            for (const IRPrefab::Spatial::ColliderRecord &record : index_->responseSolids_) {
                directSolids_.push_back(detail::makeCollisionSolid(record));
            }
            rows_ += directSolids_.size();
        }
        resolveBodies_ = index_->bodyContactCount_ > 0u;
        clearScratch();
        if (resolveBodies_) {
            fileStandingBodies();
            prepareBodyBatch();
        }
    }

    void clearScratch() {
        const std::size_t slots = static_cast<std::size_t>(IRJob::workerCount()) + 1u;
        if (candidatesByWorker_.size() < slots) {
            candidatesByWorker_.resize(slots);
            hitsByWorker_.resize(slots);
            solidsByWorker_.resize(slots);
            contactsByWorker_.resize(slots);
            contactRecordsByWorker_.resize(slots);
            sleepResultsByWorker_.resize(slots);
            sleepSupportsByWorker_.resize(slots);
            wakeIdsByWorker_.resize(slots);
            reachableSleepersByWorker_.resize(slots);
            bodyRowsByWorker_.resize(slots);
            bodySolidContactsByWorker_.resize(slots);
            bodyNeighborsByWorker_.resize(slots);
        }
        if (resolveBodies_) {
            // Every slot the solve drains: more than `slots` after an earlier
            // update with more executors.
            for (std::size_t slot = 0; slot < bodyRowsByWorker_.size(); ++slot) {
                bodyRowsByWorker_[slot].clear();
                bodySolidContactsByWorker_[slot].clear();
                bodyNeighborsByWorker_[slot].clear();
            }
        }
        constexpr std::size_t kInitialQueryCapacity = 64u;
        const std::size_t queryCapacity =
            solidCount_ < kInitialQueryCapacity ? solidCount_ : kInitialQueryCapacity;
        for (std::vector<detail::CollisionCandidate> &candidates : candidatesByWorker_) {
            candidates.clear();
            candidates.reserve(queryCapacity);
        }
        for (std::vector<IRPrefab::Spatial::ColliderHit> &hits : hitsByWorker_) {
            hits.clear();
            hits.reserve(queryCapacity);
        }
        for (std::vector<detail::CollisionSolid> &solids : solidsByWorker_) {
            solids.clear();
            solids.reserve(queryCapacity);
        }
        for (std::vector<detail::ResolvedCollisionContact> &contacts : contactsByWorker_) {
            contacts.clear();
            contacts.reserve(3u);
        }
        for (std::vector<ContactRecord> &records : contactRecordsByWorker_) {
            records.clear();
            records.reserve(6u);
        }
        for (std::vector<SleepResult> &results : sleepResultsByWorker_) {
            results.clear();
        }
        for (std::vector<IREntity::EntityId> &supports : sleepSupportsByWorker_) {
            supports.clear();
        }
        for (std::vector<IREntity::EntityId> &ids : wakeIdsByWorker_) {
            ids.clear();
        }
        sleeperWakes_.reset(slots);
        if (countsByWorker_.size() < slots) {
            countsByWorker_.resize(slots);
        }
        for (WorkerCounts &counts : countsByWorker_) {
            counts = WorkerCounts{};
        }
    }

    void tick(
        IREntity::EntityId entity,
        C_LocalTransform &localTransform,
        C_WorldTransform &worldTransform,
        C_Velocity3D &velocity,
        const C_ColliderIso3DAABB &collider,
        const C_CollisionLayer &layer,
        C_CollisionResponse &response
    ) {
        const auto worker = static_cast<std::size_t>(IRJob::workerId());
        std::vector<detail::CollisionCandidate> &candidates = candidatesByWorker_[worker];
        std::vector<IRPrefab::Spatial::ColliderHit> &hits = hitsByWorker_[worker];
        std::vector<detail::CollisionSolid> &solids = solidsByWorker_[worker];
        std::vector<detail::ResolvedCollisionContact> &contacts = contactsByWorker_[worker];
        std::vector<ContactRecord> &contactRecords = contactRecordsByWorker_[worker];
        std::vector<SleepResult> &sleepResults = sleepResultsByWorker_[worker];
        std::vector<IREntity::EntityId> &sleepSupports = sleepSupportsByWorker_[worker];
        std::vector<IREntity::EntityId> &wakeIds = wakeIdsByWorker_[worker];
        detail::SleeperWakes::Marks &wakeMarks = sleeperWakes_.marksOf(worker);
        WorkerCounts &counts = countsByWorker_[worker];
        ++counts.rows_;
        const vec3 integrated = worldTransform.translation_;

        std::uint32_t bodyFlags = 0u;
        const std::uint32_t *bodyRecord =
            deliverContacts_ || kCheckBodyRows || resolveBodies_
                ? bodyRecords_.find(entity & IREntity::IR_ENTITY_ID_BITS)
                : nullptr;
        if (bodyRecord != nullptr) {
            const IRPrefab::Spatial::ColliderRecord &record = index_->movers_[*bodyRecord].record_;
            IR_ASSERT(
                record.id_ == entity,
                "Collision response index record belongs to another body"
            );
            [[maybe_unused]] const IRPrefab::Spatial::ColliderBox bodyBox =
                IRPrefab::ColliderIndex::detail::worldBox(worldTransform, collider);
            IR_ASSERT(
                record.box_.min_ == bodyBox.min_ && record.box_.max_ == bodyBox.max_ &&
                    record.layer_ == layer.layer_,
                "Collision response body row differs from its collider index record"
            );
            bodyFlags = record.flags_;
        }

        const std::span<const detail::CollisionSolid> selectedSolids = gatherSolidsWaking(
            entity,
            worldTransform,
            velocity,
            collider,
            layer,
            response,
            bodyFlags,
            deltaTime_,
            hits,
            solids,
            [this, &wakeMarks, &wakeIds](IREntity::EntityId id) {
                sleeperWakes_.list(id, wakeMarks, wakeIds);
            },
            counts
        );
        counts.pairs_ += selectedSolids.size();

        if (resolveBodies_ && joinsBodies(worldTransform, velocity, layer, bodyFlags)) {
            gatherBody(
                entity,
                localTransform,
                worldTransform,
                velocity,
                collider,
                layer,
                response,
                bodyFlags,
                selectedSolids,
                worker
            );
            return;
        }
        bool hasAwakeContact = false;
        detail::resolveCollisionBody(
            worldTransform.translation_,
            velocity.velocity_,
            response,
            collider,
            layer,
            selectedSolids,
            deltaTime_,
            contactTolUlps_,
            candidates,
            &contacts,
            nullptr,
            &hasAwakeContact,
            !deliverContacts_
        );
        localTransform.translation_ += worldTransform.translation_ - integrated;

        const vec3 speed = velocity.velocity_;
        const bool zeroFinite = speed == vec3(0.0f) && std::isfinite(speed.x) &&
                                std::isfinite(speed.y) && std::isfinite(speed.z);
        if (response.restOnSupport_ && response.resting_ && zeroFinite && !hasAwakeContact) {
            const std::size_t supportOffset = sleepSupports.size();
            for (const detail::ResolvedCollisionContact &contact : contacts) {
                sleepSupports.push_back(contact.solid_);
            }
            sleepResults.push_back(
                SleepResult{
                    entity,
                    localTransform,
                    worldTransform,
                    velocity,
                    collider,
                    layer,
                    response,
                    supportOffset,
                    sleepSupports.size() - supportOffset,
                    restsOnFloor(worldTransform.translation_, collider, response),
                    class_
                }
            );
        }

        if (!deliverContacts_) {
            return;
        }
        for (const detail::ResolvedCollisionContact &contact : contacts) {
            recordSolidContact(entity, layer.layer_, bodyFlags, contact, class_, contactRecords);
        }
    }

    void endTick() {
        if (class_ == lastDispatchClass(COLLISION_RESPONSE)) {
            endUpdate();
        }
    }

    void endUpdate() {
        for (const WorkerCounts &counts : countsByWorker_) {
            rows_ += counts.rows_;
            pairs_ += counts.pairs_;
#ifndef IR_RELEASE
            queriedCandidates_ += counts.queriedCandidates_;
#endif
        }
        if (resolveBodies_) {
            resolveBodyContacts();
        }
        std::vector<IREntity::EntityId> rested;
        std::vector<IREntity::EntityId> wakes;
        for (const std::vector<IREntity::EntityId> &workerWakes : wakeIdsByWorker_) {
            wakes.insert(wakes.end(), workerWakes.begin(), workerWakes.end());
        }
        std::sort(wakes.begin(), wakes.end());
        wakes.erase(std::unique(wakes.begin(), wakes.end()), wakes.end());
        for (IREntity::EntityId entity : wakes) {
            IRPrefab::Collision::wake(entity);
        }
        if (resolveBodies_) {
            for (IREntity::EntityId entity : bodyWakes_) {
                IRPrefab::Collision::wakePile(entity);
            }
        }
        const std::uint64_t tick = IRSystem::getEventTickCount(IRTime::Events::UPDATE);
        for (std::size_t worker = 0; worker < sleepResultsByWorker_.size(); ++worker) {
            const std::vector<SleepResult> &results = sleepResultsByWorker_[worker];
            std::vector<IREntity::EntityId> &supports = sleepSupportsByWorker_[worker];
            for (const SleepResult &result : results) {
                const std::uint64_t interval =
                    result.class_ == kDefaultCadenceClass
                        ? 1u
                        : IRSystem::cadenceClassTicks(IRTime::Events::UPDATE, result.class_);
                if (IRPrefab::Collision::observeRested(
                        result.entity_,
                        result.local_,
                        result.world_,
                        result.velocity_,
                        result.collider_,
                        result.layer_,
                        result.response_,
                        std::span<IREntity::EntityId>(supports)
                            .subspan(result.supportOffset_, result.supportCount_),
                        result.floorSupport_,
                        tick,
                        interval
                    )) {
                    rested.push_back(result.entity_);
                }
            }
        }
        for (auto evidence = index_->sleepEvidence_.begin();
             evidence != index_->sleepEvidence_.end();) {
            if (evidence->second.lastTick_ + evidence->second.interval_ > tick) {
                ++evidence;
            } else {
                evidence = index_->sleepEvidence_.erase(evidence);
            }
        }
        std::sort(rested.begin(), rested.end());
        rested.erase(std::unique(rested.begin(), rested.end()), rested.end());
        IRPrefab::Collision::sleepRested(rested);
        if (contactBuffer_ == nullptr) {
            return;
        }
        std::size_t recordCount = 0;
        for (const std::vector<ContactRecord> &records : contactRecordsByWorker_) {
            recordCount += records.size();
        }
        contactBuffer_->responsePending_.clear();
        contactBuffer_->responsePending_.reserve(recordCount);
        for (const std::vector<ContactRecord> &records : contactRecordsByWorker_) {
            contactBuffer_->responsePending_
                .insert(contactBuffer_->responsePending_.end(), records.begin(), records.end());
        }
    }

    std::size_t solidCount() const {
        return solidCount_;
    }

    // The work of the update's body-against-body batch; all zero without one.
    IRPrefab::Collision::BodyContactCounts bodyContacts() const {
        return resolveBodies_ ? bodySolver_.counts() : IRPrefab::Collision::BodyContactCounts{};
    }

    static bool isFinite(vec3 value) {
        return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
    }

    // Whether the body batch resolves the row against other bodies.
    static bool joinsBodies(
        const C_WorldTransform &worldTransform,
        const C_Velocity3D &velocity,
        const C_CollisionLayer &layer,
        std::uint32_t bodyFlags
    ) {
        return layer.isSolid_ && (bodyFlags & IRPrefab::ColliderIndex::kBodyContact) != 0u &&
               isFinite(worldTransform.translation_) && isFinite(velocity.velocity_);
    }

    static bool restsOnFloor(
        vec3 translation, const C_ColliderIso3DAABB &collider, const C_CollisionResponse &response
    ) {
        return response.hasFloor_ && response.resting_ &&
               translation.z + collider.centerOffset_.z + collider.halfExtents_.z ==
                   response.floorZ_;
    }

    // Whether the body's solids come from its own grid query.
    bool queriesGrid(const C_CollisionLayer &layer) const {
        return layer.isSolid_ &&
               (!useDirectSolids_ || (layer.collidesWithMask_ & index_->sleeperLayerMask_) != 0u);
    }

    // Sizes each executor's scratch for the largest grid queries of the rows the
    // dispatch visits, for solids and for resting bodies, and admits every
    // sleeper a query for solids finds. Only a row that may outgrow the scratch
    // or reach a sleeper runs a query here. A tag excluded from the system after
    // its creation can leave it fewer rows than these, never more.
    void prepareQueries() {
        const PreparedScratch prepared = preparedScratch();
        if (useDirectSolids_ && index_->sleeperLayerMask_ == 0u && !prepared.bodiesMayOutgrow_) {
            return;
        }
        IR_PROFILE_SCOPE("prepareQueries");
        collectQueryNodes();
        for (WorkerCounts &counts : countsByWorker_) {
            counts.peakHits_ = 0;
            counts.peakBodyHits_ = 0;
        }
        IRJob::parallelChunks(
            queryNodeLengths_,
            queryChunks_,
            [this, prepared](int node, int rowBegin, int rowEnd) {
                prepareRows(
                    queryNodes_[static_cast<std::size_t>(node)],
                    rowBegin,
                    rowEnd,
                    prepared,
                    static_cast<std::size_t>(IRJob::workerId())
                );
            },
            queryTuning_
        );
        std::size_t peakHits = 0;
        std::size_t peakBodyHits = 0;
        for (const WorkerCounts &counts : countsByWorker_) {
            peakHits = IRMath::max(peakHits, counts.peakHits_);
            peakBodyHits = IRMath::max(peakBodyHits, counts.peakBodyHits_);
        }
        for (std::size_t worker = 0; worker < hitsByWorker_.size(); ++worker) {
            hitsByWorker_[worker].reserve(IRMath::max(peakHits, peakBodyHits));
            solidsByWorker_[worker].reserve(peakHits);
        }
        std::vector<IREntity::EntityId> &reachable = reachableSleepersByWorker_.front();
        for (std::size_t worker = 1; worker < reachableSleepersByWorker_.size(); ++worker) {
            for (IREntity::EntityId sleeper : reachableSleepersByWorker_[worker]) {
                detail::appendDistinct(reachable, sleeper);
            }
            reachableSleepersByWorker_[worker].clear();
        }
        sleeperWakes_.admit(reachable);
        reachable.clear();
        for (std::vector<IREntity::EntityId> &ids : wakeIdsByWorker_) {
            ids.reserve(ids.size() + sleeperWakes_.sleeperCount());
        }
    }

    PreparedScratch preparedScratch() const {
        constexpr std::size_t kUnbounded = std::numeric_limits<std::size_t>::max();
        PreparedScratch prepared{kUnbounded, kUnbounded, false};
        for (std::size_t worker = 0; worker < hitsByWorker_.size(); ++worker) {
            const std::size_t hits = hitsByWorker_[worker].capacity();
            prepared.bodyHits_ = IRMath::min(prepared.bodyHits_, hits);
            prepared.solidHits_ = IRMath::min(
                prepared.solidHits_,
                IRMath::min(hits, solidsByWorker_[worker].capacity())
            );
        }
        prepared.bodiesMayOutgrow_ = resolveBodies_ && restingBodyLimit() > prepared.bodyHits_;
        return prepared;
    }

    void collectQueryNodes() {
        queryNodes_.clear();
        queryNodeLengths_.clear();
        const CadenceClassTags tags = CadenceClassTags::find();
        for (IREntity::ArchetypeNode *node : IREntity::queryArchetypeNodesSimple(
                 IREntity::getArchetype<
                     C_LocalTransform,
                     C_WorldTransform,
                     C_Velocity3D,
                     C_ColliderIso3DAABB,
                     C_CollisionLayer,
                     C_CollisionResponse>(),
                 IREntity::getArchetype<C_Static, C_Sleeping>()
             )) {
            if (node->length_ == 0 || tags.classOf(node->type_) != class_) {
                continue;
            }
            queryNodes_.push_back(
                QueryNode{
                    node,
                    &IREntity::getComponentData<C_WorldTransform>(node),
                    &IREntity::getComponentData<C_Velocity3D>(node),
                    &IREntity::getComponentData<C_ColliderIso3DAABB>(node),
                    &IREntity::getComponentData<C_CollisionLayer>(node),
                    &IREntity::getComponentData<C_CollisionResponse>(node)
                }
            );
            queryNodeLengths_.push_back(node->length_);
        }
    }

    void prepareRows(
        const QueryNode &rows,
        int rowBegin,
        int rowEnd,
        const PreparedScratch &prepared,
        std::size_t worker
    ) {
        for (int row = rowBegin; row < rowEnd; ++row) {
            const C_CollisionLayer &layer = (*rows.layers_)[row];
            const bool queriesSolids = queriesGrid(layer);
            const bool queriesBodies = prepared.bodiesMayOutgrow_ && joinsBodies(rows, row);
            if (!queriesSolids && !queriesBodies) {
                continue;
            }
            const IRPrefab::Spatial::ColliderHit query = gridQuery(
                rows.node_->entities_[row],
                (*rows.transforms_)[row],
                (*rows.velocities_)[row],
                (*rows.colliders_)[row],
                layer,
                (*rows.responses_)[row],
                deltaTime_
            );
            if (queriesSolids) {
                prepareSolidQuery(query, prepared.solidHits_, worker);
            }
            if (queriesBodies && restingBodyBound(query) > prepared.bodyHits_) {
                WorkerCounts &counts = countsByWorker_[worker];
                counts.peakBodyHits_ = IRMath::max(
                    counts.peakBodyHits_,
                    queryRestingBodies(query, hitsByWorker_[worker])
                );
            }
        }
    }

    bool joinsBodies(const QueryNode &rows, int row) const {
        const std::uint32_t *record =
            bodyRecords_.find(IRPrefab::ColliderIndex::detail::rowEntity(rows.node_, row));
        return record != nullptr && joinsBodies(
                                        (*rows.transforms_)[row],
                                        (*rows.velocities_)[row],
                                        (*rows.layers_)[row],
                                        index_->movers_[*record].record_.flags_
                                    );
    }

    void prepareSolidQuery(
        const IRPrefab::Spatial::ColliderHit &query, std::size_t prepared, std::size_t worker
    ) {
        const std::size_t hitBound = IRPrefab::ColliderIndex::detail::queryHitBound(
            *index_,
            query,
            kQueryRequired,
            kQueryExcluded
        );
        const bool reachesSleepers = (query.record_.mask_ & index_->sleeperLayerMask_) != 0u;
        if (hitBound <= (reachesSleepers ? 0u : prepared)) {
            return;
        }
        std::vector<IRPrefab::Spatial::ColliderHit> &hits = hitsByWorker_[worker];
        querySolids(query, hits);
        WorkerCounts &counts = countsByWorker_[worker];
        counts.peakHits_ = IRMath::max(counts.peakHits_, hits.size());
        if (!reachesSleepers) {
            return;
        }
        for (const IRPrefab::Spatial::ColliderHit &hit : hits) {
            if ((hit.record_.flags_ & IRPrefab::ColliderIndex::kSleeper) != 0u) {
                detail::appendDistinct(reachableSleepersByWorker_[worker], hit.record_.id_);
            }
        }
    }

    void querySolids(
        const IRPrefab::Spatial::ColliderHit &query,
        std::vector<IRPrefab::Spatial::ColliderHit> &hits
    ) const {
        IRPrefab::ColliderIndex::detail::queryColliders(
            *index_,
            query,
            hits,
            kQueryRequired,
            kQueryExcluded
        );
    }

    // The solids one body is resolved against: the shared list, or its own
    // grid query into `solids`. The query also collects the sleepers the body
    // wakes, except those the body batch decides about.
    std::span<const detail::CollisionSolid> gatherSolids(
        IREntity::EntityId entity,
        const C_WorldTransform &worldTransform,
        const C_Velocity3D &velocity,
        const C_ColliderIso3DAABB &collider,
        const C_CollisionLayer &layer,
        const C_CollisionResponse &response,
        std::uint32_t bodyFlags,
        float deltaTime,
        std::vector<IRPrefab::Spatial::ColliderHit> &hits,
        std::vector<detail::CollisionSolid> &solids,
        std::vector<IREntity::EntityId> &wakeIds,
        WorkerCounts &counts
    ) const {
        return gatherSolidsWaking(
            entity,
            worldTransform,
            velocity,
            collider,
            layer,
            response,
            bodyFlags,
            deltaTime,
            hits,
            solids,
            [&wakeIds](IREntity::EntityId id) { wakeIds.push_back(id); },
            counts
        );
    }

    // `gatherSolids` that hands each sleeper the body wakes to `onWake`, so a
    // row tick can list it once however many bodies hit it.
    template <typename OnWake>
    std::span<const detail::CollisionSolid> gatherSolidsWaking(
        IREntity::EntityId entity,
        const C_WorldTransform &worldTransform,
        const C_Velocity3D &velocity,
        const C_ColliderIso3DAABB &collider,
        const C_CollisionLayer &layer,
        const C_CollisionResponse &response,
        std::uint32_t bodyFlags,
        float deltaTime,
        std::vector<IRPrefab::Spatial::ColliderHit> &hits,
        std::vector<detail::CollisionSolid> &solids,
        OnWake onWake,
        WorkerCounts &counts
    ) const {
        using namespace IRPrefab::ColliderIndex;
        solids.clear();
        if (!layer.isSolid_) {
            return {};
        }
        if (!queriesGrid(layer)) {
            return directSolids_;
        }
        const IRPrefab::Spatial::ColliderHit wakeQuery{
            IRPrefab::ColliderIndex::detail::record(
                entity,
                worldTransform,
                collider,
                layer,
                bodyFlags & kBodyContact
            ),
            velocity.velocity_ * vec3(deltaTime)
        };
        querySolids(
            gridQuery(entity, worldTransform, velocity, collider, layer, response, deltaTime),
            hits
        );
#ifndef IR_RELEASE
        counts.queriedCandidates_ += hits.size();
#endif
        for (const IRPrefab::Spatial::ColliderHit &hit : hits) {
            if (!bodiesRespond(wakeQuery.record_, hit.record_) &&
                detail::wakesSleeper(wakeQuery, hit.record_)) {
                onWake(hit.record_.id_);
            }
            if (IRPrefab::ColliderIndex::detail::responseSolid(hit.record_.flags_)) {
                solids.push_back(detail::makeCollisionSolid(hit.record_));
            }
        }
        return solids;
    }

    static void recordSolidContact(
        IREntity::EntityId body,
        std::uint32_t bodyLayer,
        std::uint32_t bodyFlags,
        const detail::ResolvedCollisionContact &contact,
        CadenceClassId clock,
        std::vector<ContactRecord> &records
    ) {
        recordContact(
            body,
            bodyLayer,
            bodyFlags,
            contact.solid_,
            contact.solidLayer_,
            contact.solidFlags_,
            contact.axis_,
            contact.sign_,
            clock,
            records
        );
    }

    // Writes the contact once for each side that listens. `sign` points from
    // `other` to `self` along `axis`; `clock` is the class whose next dispatch
    // tests the contact again.
    static void recordContact(
        IREntity::EntityId self,
        std::uint32_t selfLayer,
        std::uint32_t selfFlags,
        IREntity::EntityId other,
        std::uint32_t otherLayer,
        std::uint32_t otherFlags,
        int axis,
        int sign,
        CadenceClassId clock,
        std::vector<ContactRecord> &records
    ) {
        if ((selfFlags & IRPrefab::ColliderIndex::kListener) != 0u) {
            records.push_back(
                ContactRecord{self, other, -1.0f, axis, sign, selfLayer, otherLayer, clock}
            );
        }
        if ((otherFlags & IRPrefab::ColliderIndex::kListener) != 0u) {
            records.push_back(
                ContactRecord{other, self, -1.0f, axis, -sign, otherLayer, selfLayer, clock}
            );
        }
    }

    // Resolves an opted-in body against the solids into a batch row, leaving
    // its columns as integration wrote them.
    void gatherBody(
        IREntity::EntityId entity,
        C_LocalTransform &localTransform,
        C_WorldTransform &worldTransform,
        C_Velocity3D &velocity,
        const C_ColliderIso3DAABB &collider,
        const C_CollisionLayer &layer,
        C_CollisionResponse &response,
        std::uint32_t flags,
        std::span<const detail::CollisionSolid> solids,
        std::size_t worker
    ) {
        BodyRow row;
        row.entity_ = entity;
        row.local_ = &localTransform;
        row.world_ = &worldTransform;
        row.velocity_ = &velocity;
        row.response_ = &response;
        row.collider_ = collider;
        row.layer_ = layer;
        row.flags_ = flags;
        row.deltaTime_ = deltaTime_;
        IRPrefab::Collision::ContactBody &body = row.body_;
        body =
            contactBody(entity, worldTransform.translation_, velocity, collider, layer, response);
        body.start_ = body.integrated_ - velocity.velocity_ * vec3(deltaTime_);
        resolveAgainstSolids(row, body, solids, worker);
        body.resting_ = response.resting_;
        bodyRowsByWorker_[worker].push_back(row);

        // A sleeper, or a body whose class is not due, has no row of its own, so
        // whoever may reach it brings it in.
        using namespace IRPrefab::ColliderIndex;
        std::vector<IRPrefab::Spatial::ColliderHit> &hits = hitsByWorker_[worker];
        const IRPrefab::Spatial::ColliderHit query =
            gridQuery(entity, worldTransform, velocity, collider, layer, response, deltaTime_);
        queryRestingBodies(query, hits);
        IRPrefab::Spatial::ColliderRecord self = query.record_;
        self.flags_ = kSolid | kBodyContact;
        for (const IRPrefab::Spatial::ColliderHit &hit : hits) {
            if (bodiesRespond(self, hit.record_) && admittedNeighbors_.note(hit.record_.id_)) {
                bodyNeighborsByWorker_[worker].push_back(
                    BodyNeighbor{hit.record_.id_, hit.record_.flags_}
                );
            }
        }
    }

    // Makes room for every row and neighbor the update can gather, so no
    // body's tick allocates for either. The opted-in bodies the index sampled
    // bound the rows; the sleepers and the standing bodies bound the neighbors.
    // One executor may gather them all, so each gets the whole bound.
    void prepareBodyBatch() {
        std::size_t neighbors = index_->sleeperSupports_.size();
        for (std::size_t standing = 0; standing < standingBodies_.size(); ++standing) {
            if (standingBodies_[standing].standing_) {
                neighbors += index_->partitions_[standing].bodyContactCount_;
            }
        }
        admittedNeighbors_.reset(neighbors);
        for (std::vector<BodyRow> &rows : bodyRowsByWorker_) {
            rows.reserve(std::bit_ceil<std::size_t>(index_->bodyContactCount_));
        }
        for (std::vector<BodyNeighbor> &reached : bodyNeighborsByWorker_) {
            reached.reserve(admittedNeighbors_.capacity());
        }
    }

    // Files the opted-in bodies of each class that is not due, once per filing
    // of its partition: until the class is due again nothing moves them.
    void fileStandingBodies() {
        for (CadenceClassId cls = 1; cls < kCadenceClassCount; ++cls) {
            const ColliderClassPartition &partition = index_->partitions_[cls - 1];
            StandingBodies &bodies = standingBodies_[cls - 1];
            bodies.standing_ =
                partition.bodyContactCount_ > 0u && !cadenceClassDue(IRTime::Events::UPDATE, cls);
            if (!bodies.standing_ || bodies.filing_ == partition.filing_) {
                continue;
            }
            bodies.filing_ = partition.filing_;
            bodies.grid_.clearMovers();
            for (const IRPrefab::Spatial::ColliderHit &mover : partition.movers_) {
                if ((mover.record_.flags_ & IRPrefab::ColliderIndex::kBodyContact) == 0u) {
                    continue;
                }
                const IREntity::EntityId entity = mover.record_.id_;
                const auto world = IREntity::getComponentOptional<C_WorldTransform>(entity);
                const auto collider = IREntity::getComponentOptional<C_ColliderIso3DAABB>(entity);
                const auto layer = IREntity::getComponentOptional<C_CollisionLayer>(entity);
                if (world && collider && layer) {
                    bodies.grid_.insertMover(
                        IRPrefab::ColliderIndex::detail::record(
                            entity,
                            **world,
                            **collider,
                            **layer,
                            mover.record_.flags_ & ~IRPrefab::ColliderIndex::kSolid
                        ),
                        vec3(0.0f)
                    );
                }
            }
            bodies.grid_.build();
        }
    }

    void appendStandingBodies(
        const IRPrefab::Spatial::ColliderHit &query,
        std::vector<IRPrefab::Spatial::ColliderHit> &hits
    ) const {
        for (const StandingBodies &bodies : standingBodies_) {
            if (bodies.standing_) {
                bodies.grid_.appendQuery(query, hits, IRPrefab::ColliderIndex::kSolid);
            }
        }
    }

    // The sleepers and standing bodies near the query, among hits that may not
    // respond to it. Returns the most `hits` held on the way: the grid returns
    // every static it overlaps, and only then are the others dropped.
    std::size_t queryRestingBodies(
        const IRPrefab::Spatial::ColliderHit &query,
        std::vector<IRPrefab::Spatial::ColliderHit> &hits
    ) const {
        hits.clear();
        std::size_t peak = 0;
        if (!index_->sleeperSupports_.empty()) {
            index_->grid_.query(query, hits, kSleeperRequired);
            peak = hits.size();
            std::erase_if(hits, [](const IRPrefab::Spatial::ColliderHit &hit) {
                return (hit.record_.flags_ & IRPrefab::ColliderIndex::kSleeper) == 0u;
            });
        }
        appendStandingBodies(query, hits);
        return IRMath::max(peak, hits.size());
    }

    // At least as many as the hits `queryRestingBodies` holds for the query,
    // read from the occupancy of the cells it visits.
    std::size_t restingBodyBound(const IRPrefab::Spatial::ColliderHit &query) const {
        using IRPrefab::Spatial::detail::ColliderGridOccupancy;
        std::size_t bound =
            index_->sleeperSupports_.empty()
                ? 0u
                : ColliderGridOccupancy::hitBound(index_->grid_, query, kSleeperRequired, 0u);
        for (const StandingBodies &bodies : standingBodies_) {
            if (bodies.standing_) {
                bound += ColliderGridOccupancy::hitBound(
                    bodies.grid_,
                    query,
                    IRPrefab::ColliderIndex::kSolid,
                    0u
                );
            }
        }
        return bound;
    }

    // At least as many as the hits `queryRestingBodies` holds for any query.
    std::size_t restingBodyLimit() const {
        std::size_t limit =
            index_->sleeperSupports_.empty() ? 0u : index_->grid_.staticEntryCount();
        for (std::size_t standing = 0; standing < standingBodies_.size(); ++standing) {
            if (standingBodies_[standing].standing_) {
                limit += index_->partitions_[standing].bodyContactCount_;
            }
        }
        return limit;
    }

    static IRPrefab::Collision::ContactBody contactBody(
        IREntity::EntityId entity,
        vec3 translation,
        const C_Velocity3D &velocity,
        const C_ColliderIso3DAABB &collider,
        const C_CollisionLayer &layer,
        const C_CollisionResponse &response
    ) {
        IRPrefab::Collision::ContactBody body;
        body.entity_ = entity;
        body.start_ = translation;
        body.integrated_ = translation;
        body.end_ = translation;
        body.integratedVelocity_ = velocity.velocity_;
        body.velocity_ = velocity.velocity_;
        body.halfExtents_ = collider.halfExtents_;
        body.centerOffset_ = collider.centerOffset_;
        body.layer_ = layer.layer_;
        body.mask_ = layer.collidesWithMask_;
        body.restitution_ = response.restitution_;
        body.friction_ = response.friction_;
        body.restSpeed_ = response.restSpeed_;
        body.restOnSupport_ = response.restOnSupport_;
        return body;
    }

    static float floorTarget(const BodyRow &row) {
        return row.response_->floorZ_ -
               (row.collider_.centerOffset_ + row.collider_.halfExtents_).z;
    }

    // The solid response of one batch body, from `body.end_` as integrated and
    // `body.velocity_` as the velocity that got it there.
    void resolveAgainstSolids(
        BodyRow &row,
        IRPrefab::Collision::ContactBody &body,
        std::span<const detail::CollisionSolid> solids,
        std::size_t worker
    ) {
        const C_CollisionResponse &settings = *row.response_;
        const vec3 start = body.end_ - body.velocity_ * vec3(row.deltaTime_);
        std::vector<detail::ResolvedCollisionContact> &contacts = contactsByWorker_[worker];
        bool startsInside = false;
        detail::resolveCollisionBody(
            body.end_,
            body.velocity_,
            *row.response_,
            row.collider_,
            row.layer_,
            solids,
            row.deltaTime_,
            contactTolUlps_,
            candidatesByWorker_[worker],
            &contacts,
            &startsInside
        );
        body.checkObstacles_ = startsInside || (settings.hasFloor_ && start.z > floorTarget(row));
        bool supported = settings.hasFloor_ && body.end_.z == floorTarget(row);
        std::vector<detail::ResolvedCollisionContact> &kept = bodySolidContactsByWorker_[worker];
        row.contacts_ = ContactRange{worker, kept.size(), contacts.size()};
        for (const detail::ResolvedCollisionContact &contact : contacts) {
            supported = supported || (contact.axis_ == 2 && contact.sign_ < 0);
            kept.push_back(contact);
        }
        body.supported_ = supported;
    }

    // What the solver asks about the floor and the solids. Main thread, after
    // the dispatch.
    struct BodyObstacles {
        System &system_;

        void resolveHeldAt(IRPrefab::Collision::ContactBody &body, float z) {
            BodyRow &row = system_.bodyRows_[body.row_];
            body.end_ = vec3(body.integrated_.x, body.integrated_.y, z);
            body.velocity_ = vec3(body.integratedVelocity_.x, body.integratedVelocity_.y, 0.0f);
            C_WorldTransform held = *row.world_;
            held.translation_ = body.end_;
            std::vector<IREntity::EntityId> ignoredWakes;
            const std::span<const detail::CollisionSolid> solids = system_.gatherSolids(
                row.entity_,
                held,
                C_Velocity3D{body.velocity_},
                row.collider_,
                row.layer_,
                *row.response_,
                row.flags_,
                row.deltaTime_,
                system_.hitsByWorker_[0],
                system_.solidsByWorker_[0],
                ignoredWakes,
                system_.countsByWorker_[0]
            );
            system_.resolveAgainstSolids(row, body, solids, 0u);
            body.resting_ = row.response_->resting_;
        }

        float clearZ(const IRPrefab::Collision::ContactBody &body, float z) {
            return system_.clearOfObstacles(system_.bodyRows_[body.row_], body, z);
        }
    };

    // Climbs from `z` over the floor, the solids, and the sleepers and standing
    // bodies the body responds to. Each step clears one of finitely many boxes
    // for good.
    float
    clearOfObstacles(const BodyRow &row, const IRPrefab::Collision::ContactBody &body, float z) {
        using namespace IRPrefab::ColliderIndex;
        vec3 position(body.position_.x, body.position_.y, z);
        if (row.response_->hasFloor_) {
            position.z = IRMath::min(position.z, floorTarget(row));
        }
        std::vector<IRPrefab::Spatial::ColliderHit> &hits = hitsByWorker_[0];
        const float nearZ = (row.collider_.centerOffset_ + row.collider_.halfExtents_).z;
        for (bool climbed = true; climbed;) {
            climbed = false;
            C_WorldTransform at = *row.world_;
            at.translation_ = position;
            const IRPrefab::Spatial::ColliderRecord self = IRPrefab::ColliderIndex::detail::record(
                row.entity_,
                at,
                row.collider_,
                row.layer_,
                kBodyContact
            );
            const IRPrefab::Spatial::ColliderHit query{self};
            // The excluded flag only skips chunks whose movers are all response
            // bodies. A sleeper is filed as a static, so it is always returned.
            IRPrefab::ColliderIndex::detail::queryColliders(
                *index_,
                query,
                hits,
                kSolid,
                kResponseBody
            );
            std::erase_if(hits, [&self](const IRPrefab::Spatial::ColliderHit &hit) {
                const bool sleeper =
                    (hit.record_.flags_ & kSleeper) != 0u && bodiesRespond(self, hit.record_);
                return !sleeper &&
                       !IRPrefab::ColliderIndex::detail::responseSolid(hit.record_.flags_);
            });
            const std::size_t fixed = hits.size();
            appendStandingBodies(query, hits);
            hits.erase(
                std::remove_if(
                    hits.begin() + static_cast<std::ptrdiff_t>(fixed),
                    hits.end(),
                    [&self](const IRPrefab::Spatial::ColliderHit &hit) {
                        return !bodiesRespond(self, hit.record_);
                    }
                ),
                hits.end()
            );
            for (const IRPrefab::Spatial::ColliderHit &hit : hits) {
                const IRPrefab::Spatial::ColliderRecord &other = hit.record_;
                const float tol = detail::collisionContactTolerance(
                    IRMath::max(self.contactMagnitude_, other.contactMagnitude_),
                    contactTolUlps_
                );
                const vec3 low = self.box_.min_ + vec3(tol);
                const vec3 high = self.box_.max_ - vec3(tol);
                if (low.x < other.box_.max_.x && high.x > other.box_.min_.x &&
                    low.y < other.box_.max_.y && high.y > other.box_.min_.y &&
                    low.z < other.box_.max_.z && high.z > other.box_.min_.z) {
                    position.z = IRMath::min(position.z, other.box_.min_.z - nearZ);
                    climbed = true;
                }
            }
        }
        return position.z;
    }

    void resolveBodyContacts() {
        IR_PROFILE_SCOPE("resolveBodyContacts");
        bodyRows_.clear();
        bodyNeighbors_.clear();
        for (std::size_t worker = 0; worker < bodyRowsByWorker_.size(); ++worker) {
            bodyRows_.insert(
                bodyRows_.end(),
                bodyRowsByWorker_[worker].begin(),
                bodyRowsByWorker_[worker].end()
            );
            bodyNeighbors_.insert(
                bodyNeighbors_.end(),
                bodyNeighborsByWorker_[worker].begin(),
                bodyNeighborsByWorker_[worker].end()
            );
        }
        std::sort(
            bodyNeighbors_.begin(),
            bodyNeighbors_.end(),
            [](const BodyNeighbor &a, const BodyNeighbor &b) { return a.entity_ < b.entity_; }
        );
        for (const BodyNeighbor &neighbor : bodyNeighbors_) {
            gatherNeighbor(neighbor);
        }
        bodies_.clear();
        for (std::uint32_t row = 0; row < bodyRows_.size(); ++row) {
            bodies_.push_back(bodyRows_[row].body_);
            bodies_.back().row_ = row;
        }
        bodySolver_.tolUlps_ = contactTolUlps_;
        BodyObstacles obstacles{*this};
        bodySolver_.solve(bodies_, obstacles);
        applyBodyPairs();
        for (std::uint32_t index = 0; index < bodies_.size(); ++index) {
            writeBody(index);
        }
    }

    // Brings in a sleeper, or a body whose class is not due, that the batch can
    // reach: one read of its components for the whole batch, however many
    // bodies reach it. The batch gives it velocity and never moves it.
    void gatherNeighbor(const BodyNeighbor &neighbor) {
        const IREntity::EntityId entity = neighbor.entity_;
        const auto local = IREntity::getComponentOptional<C_LocalTransform>(entity);
        const auto world = IREntity::getComponentOptional<C_WorldTransform>(entity);
        const auto velocity = IREntity::getComponentOptional<C_Velocity3D>(entity);
        const auto collider = IREntity::getComponentOptional<C_ColliderIso3DAABB>(entity);
        const auto layer = IREntity::getComponentOptional<C_CollisionLayer>(entity);
        const auto response = IREntity::getComponentOptional<C_CollisionResponse>(entity);
        if (!local || !world || !velocity || !collider || !layer || !response) {
            return;
        }
        BodyRow row;
        row.entity_ = entity;
        row.local_ = *local;
        row.world_ = *world;
        row.velocity_ = *velocity;
        row.response_ = *response;
        row.collider_ = **collider;
        row.layer_ = **layer;
        row.flags_ = neighbor.flags_;
        row.sleeping_ = (neighbor.flags_ & IRPrefab::ColliderIndex::kSleeper) != 0u;
        row.body_ = contactBody(
            entity,
            (*world)->translation_,
            **velocity,
            **collider,
            **layer,
            **response
        );
        IRPrefab::Collision::ContactBody &body = row.body_;
        body.fixed_ = true;
        body.resting_ = row.sleeping_ || (*response)->resting_;
        body.supported_ = body.resting_ ||
                          ((*response)->hasFloor_ && (*world)->translation_.z == floorTarget(row));
        // Its support takes the fall a force has given it since its class was
        // last due, so it does not sink away from what stands on it.
        if (body.supported_) {
            body.velocity_.z = IRMath::min(body.velocity_.z, 0.0f);
            body.integratedVelocity_ = body.velocity_;
        }
        bodyRows_.push_back(row);
    }

    // The class whose next dispatch resolves the pair again: the one of the
    // faster class that is awake.
    static CadenceClassId pairClock(const BodyRow &a, const BodyRow &b) {
        using namespace IRPrefab::ColliderIndex;
        const CadenceClassId classA = flagsClass(a.flags_);
        const CadenceClassId classB = flagsClass(b.flags_);
        if (a.sleeping_ || b.sleeping_) {
            return a.sleeping_ ? classB : classA;
        }
        return fasterClass(classB, classA) ? classB : classA;
    }

    // Turns the solver's pairs into contact records, supports and wakes.
    void applyBodyPairs() {
        using IRPrefab::Collision::BodyContactKind;
        bodySupports_.clear();
        bodyWakes_.clear();
        for (const IRPrefab::Collision::BodyPair &pair : bodySolver_.pairs()) {
            if (pair.kind_ == BodyContactKind::NONE) {
                continue;
            }
            const IRPrefab::Collision::ContactBody &a = bodies_[pair.a_];
            const IRPrefab::Collision::ContactBody &b = bodies_[pair.b_];
            const BodyRow &rowA = bodyRows_[a.row_];
            const BodyRow &rowB = bodyRows_[b.row_];
            if (pair.axis_ == 2) {
                const bool aIsUpper = pair.side_ > 0;
                bodySupports_.emplace_back(
                    aIsUpper ? pair.a_ : pair.b_,
                    (aIsUpper ? b : a).entity_
                );
            }
            if (pair.kind_ != BodyContactKind::HELD) {
                if (rowA.sleeping_) {
                    bodyWakes_.push_back(a.entity_);
                }
                if (rowB.sleeping_) {
                    bodyWakes_.push_back(b.entity_);
                }
            }
            if (deliverContacts_) {
                recordContact(
                    a.entity_,
                    a.layer_,
                    rowA.flags_,
                    b.entity_,
                    b.layer_,
                    rowB.flags_,
                    pair.axis_,
                    -pair.side_,
                    pairClock(rowA, rowB),
                    contactRecordsByWorker_[0]
                );
            }
        }
        std::sort(bodySupports_.begin(), bodySupports_.end());
        std::sort(bodyWakes_.begin(), bodyWakes_.end());
        bodyWakes_.erase(std::unique(bodyWakes_.begin(), bodyWakes_.end()), bodyWakes_.end());
    }

    void writeBody(std::uint32_t index) {
        const IRPrefab::Collision::ContactBody &body = bodies_[index];
        const BodyRow &row = bodyRows_[body.row_];
        if (body.fixed_) {
            // Only what the batch gave it: the rest of its velocity is still to
            // be integrated.
            row.velocity_->velocity_ += body.velocity_ - row.body_.velocity_;
            return;
        }
        row.velocity_->velocity_ = body.velocity_;
        row.local_->translation_ += body.position_ - row.world_->translation_;
        row.world_->translation_ = body.position_;
        row.response_->resting_ = body.resting_;

        std::vector<IREntity::EntityId> &supports = sleepSupportsByWorker_[0];
        const std::size_t supportOffset = supports.size();
        const std::vector<detail::ResolvedCollisionContact> &contacts =
            bodySolidContactsByWorker_[row.contacts_.worker_];
        for (std::size_t contact = 0; contact < row.contacts_.count_; ++contact) {
            const detail::ResolvedCollisionContact &solid =
                contacts[row.contacts_.offset_ + contact];
            supports.push_back(solid.solid_);
            if (deliverContacts_) {
                recordSolidContact(
                    row.entity_,
                    row.layer_.layer_,
                    row.flags_,
                    solid,
                    IRPrefab::ColliderIndex::flagsClass(row.flags_),
                    contactRecordsByWorker_[0]
                );
            }
        }
        for (auto support = std::lower_bound(
                 bodySupports_.begin(),
                 bodySupports_.end(),
                 std::pair{index, IREntity::EntityId{0}}
             );
             support != bodySupports_.end() && support->first == index;
             ++support) {
            supports.push_back(support->second);
        }
        sleepResultsByWorker_[0].push_back(
            SleepResult{
                row.entity_,
                *row.local_,
                *row.world_,
                *row.velocity_,
                row.collider_,
                row.layer_,
                *row.response_,
                supportOffset,
                supports.size() - supportOffset,
                restsOnFloor(body.position_, row.collider_, *row.response_),
                IRPrefab::ColliderIndex::flagsClass(row.flags_)
            }
        );
    }

    // The index records of this dispatch's class, whose bodies alone it
    // visits.
    void fillBodyRecords() {
        const std::uint32_t begin = index_->classBegin_[class_];
        const std::uint32_t end = index_->classBegin_[class_ + 1u];
        std::size_t bodies = 0;
        for (std::uint32_t record = begin; record < end; ++record) {
            if ((index_->movers_[record].record_.flags_ & IRPrefab::ColliderIndex::kResponseBody) !=
                0u) {
                ++bodies;
            }
        }
        bodyRecords_.reset(bodies);
        for (std::uint32_t record = begin; record < end; ++record) {
            const IRPrefab::Spatial::ColliderRecord &mover = index_->movers_[record].record_;
            if ((mover.flags_ & IRPrefab::ColliderIndex::kResponseBody) == 0u) {
                continue;
            }
            bodyRecords_.insert(mover.id_ & IREntity::IR_ENTITY_ID_BITS, record);
        }
    }

    // The body's swept box, reaching down to its floor when it starts below
    // it, padded by the narrow phase's contact tolerance.
    IRPrefab::Spatial::ColliderHit gridQuery(
        IREntity::EntityId entity,
        const C_WorldTransform &worldTransform,
        const C_Velocity3D &velocity,
        const C_ColliderIso3DAABB &collider,
        const C_CollisionLayer &layer,
        const C_CollisionResponse &response,
        float deltaTime
    ) const {
        const vec3 integrated = worldTransform.translation_;
        IRPrefab::Spatial::ColliderBox queryBox =
            IRPrefab::ColliderIndex::detail::worldBox(worldTransform, collider);
        if (response.hasFloor_) {
            queryBox.min_.z =
                IRMath::min(queryBox.min_.z, response.floorZ_ - 2.0f * collider.halfExtents_.z);
        }
        const vec3 start = integrated - velocity.velocity_ * vec3(deltaTime);
        const float queryMagnitude =
            IRMath::max(detail::maxAbsComponent(start), detail::maxAbsComponent(integrated)) +
            detail::maxAbsComponent(collider.centerOffset_) +
            detail::maxAbsComponent(collider.halfExtents_);
        const float queryPad = 3.0f * detail::collisionContactTolerance(
                                          IRMath::max(queryMagnitude, index_->maxContactMagnitude_),
                                          contactTolUlps_
                                      );
        queryBox.min_ -= vec3(queryPad);
        queryBox.max_ += vec3(queryPad);
        return IRPrefab::Spatial::ColliderHit{
            IRPrefab::Spatial::ColliderRecord{
                entity,
                queryBox,
                layer.layer_,
                layer.collidesWithMask_,
                0u,
                0.0f
            },
            velocity.velocity_ * vec3(deltaTime)
        };
    }

    static SystemId create() {
        const SystemId id = registerSystem<
            COLLISION_RESPONSE,
            C_LocalTransform,
            C_WorldTransform,
            C_Velocity3D,
            C_ColliderIso3DAABB,
            C_CollisionLayer,
            C_CollisionResponse,
            ParallelSafe>("CollisionResponse");
        IRPrefab::Collision::applyClassCollides(id);
        return id;
    }
};

} // namespace IRSystem

#endif /* SYSTEM_COLLISION_RESPONSE_H */
