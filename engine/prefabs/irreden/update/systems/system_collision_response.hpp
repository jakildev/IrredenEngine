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
#include <irreden/update/collider_index.hpp>
#include <irreden/update/components/component_collider_iso3d_aabb.hpp>
#include <irreden/update/components/component_collision_layer.hpp>
#include <irreden/update/components/component_collision_response.hpp>
#include <irreden/update/components/component_contact_buffer.hpp>
#include <irreden/update/components/component_velocity_3d.hpp>

#include <bit>
#include <cstdint>
#include <limits>
#include <span>
#include <vector>

using namespace IRComponents;
using namespace IRMath;

namespace IRSystem {

// Rounding allowance, in float ulps of the pair's coordinate magnitude, used
// only to classify contacts. The sweep start, two separately built faces and
// the center-space subtractions each lose up to a couple of ulps; 8 doubles
// that worst case.
constexpr float kCollisionContactTolUlps = 8.0f;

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

// One dispatch's map from a body's entity id to its record in the index's
// mover array: open addressing with linear probing, at most half full. Sized
// by the bodies of the dispatch, never by their ids, which only ever grow.
class BodyRecordTable {
  public:
    // Empties the table and makes room for `bodies` inserts, keeping its
    // allocation.
    void reset(std::size_t bodies) {
        slots_.assign(bodies == 0u ? 0u : std::bit_ceil(2u * bodies), Slot{});
    }

    void insert(IREntity::EntityId entity, std::uint32_t record) {
        std::size_t slot = home(entity);
        while (slots_[slot].entity_ != IREntity::kNullEntity) {
            slot = (slot + 1u) & (slots_.size() - 1u);
        }
        slots_[slot] = Slot{entity, record};
    }

    // Null when the body has no record this dispatch.
    const std::uint32_t *find(IREntity::EntityId entity) const {
        if (slots_.empty()) {
            return nullptr;
        }
        std::size_t slot = home(entity);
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

    // Multiplicative hash, its top bits: bodies spawned a fixed number of ids
    // apart would share their low bits.
    std::size_t home(IREntity::EntityId entity) const {
        const std::uint64_t mixed = static_cast<std::uint64_t>(entity) * 0x9e3779b97f4a7c15ull;
        return static_cast<std::size_t>(mixed >> (64 - std::countr_zero(slots_.size())));
    }

    std::vector<Slot> slots_;
};

inline float maxAbsComponent(vec3 value) {
    const vec3 magnitude = IRMath::abs(value);
    return IRMath::max(magnitude.x, IRMath::max(magnitude.y, magnitude.z));
}

inline float collisionContactTolerance(float magnitude, float tolUlps) {
    return tolUlps * std::numeric_limits<float>::epsilon() * IRMath::max(1.0f, magnitude);
}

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
// already overlaps at the sweep start is ignored for the tick. `scratch` is
// cleared on entry.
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
    std::vector<ResolvedCollisionContact> *resolvedContacts = nullptr
) {
    scratch.clear();
    if (resolvedContacts != nullptr) {
        resolvedContacts->clear();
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
    // The body's box over the whole sweep, in world space.
    const vec3 sweptBoxMin = sweptMin + farOffset;
    const vec3 sweptBoxMax = sweptMax + nearOffset;

    if (layer.isSolid_) {
        const float bodyMagnitude = IRMath::max(maxAbsComponent(start), maxAbsComponent(end)) +
                                    maxAbsComponent(collider.centerOffset_) +
                                    maxAbsComponent(collider.halfExtents_);
        for (const CollisionSolid &solid : solids) {
            if ((layer.collidesWithMask_ & solid.layer_) == 0u) {
                continue;
            }
            const float tol =
                collisionContactTolerance(IRMath::max(bodyMagnitude, solid.magnitude_), tolUlps);
            // A clamp can leave the body up to `tol` outside its swept
            // bounds, and this world-space test rounds differently from the
            // center-space faces by under `tol`: pad 3 * tol so the reject
            // never drops a face the axis passes would admit.
            const float pad = 3.0f * tol;
            if (sweptBoxMax.x + pad < solid.min_.x || sweptBoxMin.x - pad > solid.max_.x ||
                sweptBoxMax.y + pad < solid.min_.y || sweptBoxMin.y - pad > solid.max_.y ||
                sweptBoxMax.z + pad < solid.min_.z || sweptBoxMin.z - pad > solid.max_.z) {
                continue;
            }
            const vec3 eMin = solid.min_ - nearOffset;
            const vec3 eMax = solid.max_ - farOffset;
            if (overlapsOpenWithin(start.x, eMin.x, eMax.x, tol) &&
                overlapsOpenWithin(start.y, eMin.y, eMax.y, tol) &&
                overlapsOpenWithin(start.z, eMin.z, eMax.z, tol)) {
                continue;
            }
            scratch.push_back(CollisionCandidate{eMin, eMax, tol, &solid});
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
            for (const CollisionCandidate &candidate : scratch) {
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
        }
        if (a == 2 && response.hasFloor_ && target > floorTarget) {
            target = floorTarget;
            intoSign = 1.0f;
        }
        if (intoSign != 0.0f) {
            if (resolvedContacts != nullptr) {
                const bool movingPositive = intoSign > 0.0f;
                for (const CollisionCandidate &candidate : scratch) {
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
// Class 0 is dispatched first in every update: it resolves the solids every
// class's dispatch reads and starts the update's counts and pending contacts.
//
// `rows_` and `pairs_` count one update's work, read after it through
// getSystemParams (docs/design/collision-broad-phase.md, "The measurement
// slice"). `rows_` is each response body dispatched; `pairs_` is each nearby
// indexed solid passed to narrow phase.
template <> struct System<COLLISION_RESPONSE> {
    static constexpr Concurrency kConcurrency = Concurrency::PARALLEL_FOR;
    static constexpr bool kCadenceClassed = true;
    static constexpr std::size_t kMaxDirectSolidLimit =
        IRPrefab::ColliderIndex::kMaxDirectResponseSolids;

    // One executor's counts, padded to its own cache line.
    struct alignas(64) WorkerCounts {
        std::uint64_t rows_ = 0;
        std::uint64_t pairs_ = 0;
        std::uint64_t queriedCandidates_ = 0;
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
    // (0 = main thread). Capacity is retained between dispatches.
    std::vector<std::vector<detail::CollisionCandidate>> candidatesByWorker_;
    std::vector<std::vector<IRPrefab::Spatial::ColliderHit>> hitsByWorker_;
    std::vector<std::vector<detail::CollisionSolid>> solidsByWorker_;
    std::vector<std::vector<detail::ResolvedCollisionContact>> contactsByWorker_;
    std::vector<std::vector<ContactRecord>> contactRecordsByWorker_;
    std::vector<std::vector<SleepResult>> sleepResultsByWorker_;
    std::vector<std::vector<IREntity::EntityId>> sleepSupportsByWorker_;
    std::vector<std::vector<IREntity::EntityId>> wakeIdsByWorker_;
    std::vector<WorkerCounts> countsByWorker_;
    detail::BodyRecordTable bodyRecords_;
    bool useDirectSolids_ = false;

    void beginTick() {
        IR_PROFILE_FUNCTION(IR_PROFILER_COLOR_UPDATE);
        deltaTime_ = static_cast<float>(classDeltaTime(COLLISION_RESPONSE));
        class_ = dispatchClass(COLLISION_RESPONSE);
        if (class_ == kDefaultCadenceClass) {
            beginUpdate();
        }
        if (deliverContacts_ || kCheckBodyRows) {
            fillBodyRecords();
        }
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
        }
        for (std::vector<detail::CollisionCandidate> &candidates : candidatesByWorker_) {
            candidates.reserve(solidCount_);
        }
        constexpr std::size_t kInitialQueryCapacity = 64u;
        const std::size_t queryCapacity =
            solidCount_ < kInitialQueryCapacity ? solidCount_ : kInitialQueryCapacity;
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
        if (countsByWorker_.size() < slots) {
            countsByWorker_.resize(slots);
        }
        for (WorkerCounts &counts : countsByWorker_) {
            counts = WorkerCounts{};
        }
    }

    // Runs once per update, so a wake class 0's bodies requested does not
    // rebuild the index under the dispatches after it.
    void beginUpdate() {
        rows_ = 0;
        pairs_ = 0;
        queriedCandidates_ = 0;
        IRPrefab::ColliderIndex::build();
        index_ = &IREntity::singleton<C_ColliderIndex>();
        contactBuffer_ = IREntity::singletonOrNull<C_ContactBuffer>();
        if (contactBuffer_ != nullptr) {
            contactBuffer_->responsePending_.clear();
        }
        deliverContacts_ = contactBuffer_ != nullptr && index_->listenerCount_ > 0u;
        solidCount_ = index_->solidCount_;
        IR_ASSERT(
            directSolidLimit_ <= kMaxDirectSolidLimit,
            "Collision response direct-solid limit exceeds its fixed maximum"
        );
        directSolids_.clear();
        useDirectSolids_ = solidCount_ <= directSolidLimit_ && index_->sleeperSupports_.empty();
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
        WorkerCounts &counts = countsByWorker_[worker];
        ++counts.rows_;
        const vec3 integrated = worldTransform.translation_;
        solids.clear();
        std::span<const detail::CollisionSolid> selectedSolids;
        if (layer.isSolid_ && useDirectSolids_) {
            selectedSolids = directSolids_;
        } else if (layer.isSolid_) {
            const IRPrefab::Spatial::ColliderHit query =
                gridQuery(entity, worldTransform, velocity, collider, layer, response);
            const IRPrefab::Spatial::ColliderHit wakeQuery{
                IRPrefab::ColliderIndex::detail::record(
                    entity,
                    worldTransform,
                    collider,
                    layer,
                    0u
                ),
                velocity.velocity_ * vec3(deltaTime_)
            };
            IRPrefab::ColliderIndex::detail::queryColliders(
                *index_,
                query,
                hits,
                IRPrefab::ColliderIndex::kSolid,
                IRPrefab::ColliderIndex::kResponseBody
            );
#ifndef IR_RELEASE
            counts.queriedCandidates_ += hits.size();
#endif
            for (const IRPrefab::Spatial::ColliderHit &hit : hits) {
                if (detail::wakesSleeper(wakeQuery, hit.record_)) {
                    wakeIds.push_back(hit.record_.id_);
                }
                if ((hit.record_.flags_ & IRPrefab::ColliderIndex::kSolid) == 0u ||
                    (hit.record_.flags_ & IRPrefab::ColliderIndex::kResponseBody) != 0u) {
                    continue;
                }
                solids.push_back(detail::makeCollisionSolid(hit.record_));
            }
            selectedSolids = solids;
        }
        counts.pairs_ += selectedSolids.size();

        std::uint32_t bodyFlags = 0u;
        const std::uint32_t *bodyRecord =
            deliverContacts_ || kCheckBodyRows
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
            &contacts
        );
        localTransform.translation_ += worldTransform.translation_ - integrated;

        const std::size_t supportOffset = sleepSupports.size();
        for (const detail::ResolvedCollisionContact &contact : contacts) {
            sleepSupports.push_back(contact.solid_);
        }
        const bool floorSupport =
            response.hasFloor_ && response.resting_ &&
            worldTransform.translation_.z + collider.centerOffset_.z + collider.halfExtents_.z ==
                response.floorZ_;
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
                floorSupport
            }
        );

        if (!deliverContacts_) {
            return;
        }
        for (const detail::ResolvedCollisionContact &contact : contacts) {
            if ((bodyFlags & IRPrefab::ColliderIndex::kListener) != 0u) {
                contactRecords.push_back(
                    ContactRecord{
                        entity,
                        contact.solid_,
                        -1.0f,
                        contact.axis_,
                        contact.sign_,
                        layer.layer_,
                        contact.solidLayer_,
                        class_
                    }
                );
            }
            if ((contact.solidFlags_ & IRPrefab::ColliderIndex::kListener) != 0u) {
                contactRecords.push_back(
                    ContactRecord{
                        contact.solid_,
                        entity,
                        -1.0f,
                        contact.axis_,
                        -contact.sign_,
                        contact.solidLayer_,
                        layer.layer_,
                        class_
                    }
                );
            }
        }
    }

    void endTick() {
        for (const WorkerCounts &counts : countsByWorker_) {
            rows_ += counts.rows_;
            pairs_ += counts.pairs_;
#ifndef IR_RELEASE
            queriedCandidates_ += counts.queriedCandidates_;
#endif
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
        const std::uint64_t tick = IRSystem::getEventTickCount(IRTime::Events::UPDATE);
        const std::uint64_t interval =
            class_ == kDefaultCadenceClass
                ? 1u
                : IRSystem::cadenceClassTicks(IRTime::Events::UPDATE, class_);
        for (std::size_t worker = 0; worker < sleepResultsByWorker_.size(); ++worker) {
            const std::vector<SleepResult> &results = sleepResultsByWorker_[worker];
            std::vector<IREntity::EntityId> &supports = sleepSupportsByWorker_[worker];
            for (const SleepResult &result : results) {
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
        std::sort(rested.begin(), rested.end());
        rested.erase(std::unique(rested.begin(), rested.end()), rested.end());
        IRPrefab::Collision::sleepRested(rested);
        if (contactBuffer_ == nullptr) {
            return;
        }
        std::size_t recordCount = contactBuffer_->responsePending_.size();
        for (const std::vector<ContactRecord> &records : contactRecordsByWorker_) {
            recordCount += records.size();
        }
        contactBuffer_->responsePending_.reserve(recordCount);
        for (const std::vector<ContactRecord> &records : contactRecordsByWorker_) {
            contactBuffer_->responsePending_
                .insert(contactBuffer_->responsePending_.end(), records.begin(), records.end());
        }
    }

    std::size_t solidCount() const {
        return solidCount_;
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
        const C_CollisionResponse &response
    ) const {
        const vec3 integrated = worldTransform.translation_;
        IRPrefab::Spatial::ColliderBox queryBox =
            IRPrefab::ColliderIndex::detail::worldBox(worldTransform, collider);
        if (response.hasFloor_) {
            queryBox.min_.z =
                IRMath::min(queryBox.min_.z, response.floorZ_ - 2.0f * collider.halfExtents_.z);
        }
        const vec3 start = integrated - velocity.velocity_ * vec3(deltaTime_);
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
            velocity.velocity_ * vec3(deltaTime_)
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
