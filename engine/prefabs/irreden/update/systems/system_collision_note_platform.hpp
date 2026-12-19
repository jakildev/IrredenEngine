#ifndef SYSTEM_COLLISION_NOTE_PLATFORM_H
#define SYSTEM_COLLISION_NOTE_PLATFORM_H

#include <irreden/ir_system.hpp>
#include <irreden/ir_entity.hpp>
#include <irreden/ir_job.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_profile.hpp>
#include <irreden/math/physics.hpp>

#include <irreden/entity/components/component_world_transform.hpp>
#include <irreden/system/components/component_static.hpp>
#include <irreden/update/collider_index.hpp>
#include <irreden/update/components/component_collider_index.hpp>
#include <irreden/update/components/component_collider_iso3d_aabb.hpp>
#include <irreden/update/components/component_collider_mover.hpp>
#include <irreden/update/components/component_collision_layer.hpp>
#include <irreden/update/components/component_contact_buffer.hpp>
#include <irreden/update/components/component_contact_event.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

using namespace IRComponents;
using namespace IRMath;

namespace IRSystem {

namespace detail {
inline vec3 contactNormal(int axis, int sign) {
    vec3 normal(0.0f);
    if (axis != kSweptAabbNoAxis) {
        normal[axis] = static_cast<float>(sign);
    }
    return normal;
}

// No index record: a static listener, or one the pending response contact
// names whose row carries no current record.
inline constexpr std::uint32_t kNoMoverRecord = std::numeric_limits<std::uint32_t>::max();
inline constexpr std::uint32_t kNoContactGroup = std::numeric_limits<std::uint32_t>::max();

// Rounding allowance of a query box, in float ulps of the mover's coordinate
// magnitude: the sweep rounds its start and entry differently from the grown
// boxes the grid compares.
inline constexpr float kContactQueryPadUlps = 8.0f;

// A listener's contact, with the listener's record in the index's mover array.
struct ListenerContact {
    ContactRecord record_;
    std::uint32_t moverRecord_;
};

// One listener's range of the contact buffer.
struct ContactGroup {
    IREntity::EntityId listener_;
    std::uint32_t moverRecord_;
    std::uint32_t first_;
    std::uint32_t count_;
    bool written_;
};

// The sweep of one pair, `lower` being the lower entity id's record, so both
// contacts of the pair come from one result. Rounding can lose a landing that
// ends flush with a face when the pair is tested from one side only, so a miss
// is tested again from the other.
inline SweptAabbHit sweptPairHit(
    const IRPrefab::Spatial::ColliderHit &lower, const IRPrefab::Spatial::ColliderHit &higher
) {
    const IRPrefab::Spatial::ColliderBox &a = lower.record_.box_;
    const IRPrefab::Spatial::ColliderBox &b = higher.record_.box_;
    const vec3 motion = lower.displacement_ - higher.displacement_;
    SweptAabbHit hit = sweptAabbHit(a.min_, a.max_, b.min_, b.max_, motion);
    if (!hit.hit_) {
        hit = sweptAabbHit(b.min_, b.max_, a.min_, a.max_, -motion);
        hit.sign_ = -hit.sign_;
    }
    return hit;
}

inline IRPrefab::Spatial::ColliderHit contactQuery(const IRPrefab::Spatial::ColliderHit &mover) {
    const vec3 travel = IRMath::abs(mover.displacement_);
    const float magnitude =
        mover.record_.contactMagnitude_ + IRMath::max(travel.x, IRMath::max(travel.y, travel.z));
    const vec3 pad(
        kContactQueryPadUlps * std::numeric_limits<float>::epsilon() * IRMath::max(1.0f, magnitude)
    );
    IRPrefab::Spatial::ColliderHit query = mover;
    query.record_.box_.min_ -= pad;
    query.record_.box_.max_ += pad;
    return query;
}

inline bool contactTimeLess(const ListenerContact &a, const ListenerContact &b) {
    if (a.record_.self_ != b.record_.self_) {
        return a.record_.self_ < b.record_.self_;
    }
    if (a.record_.time_ != b.record_.time_) {
        return a.record_.time_ < b.record_.time_;
    }
    return a.record_.other_ < b.record_.other_;
}

// Groups the records of one ordered pair, the one to keep first: the earliest,
// and at one time the one that names a face.
inline bool contactPairLess(const ListenerContact &a, const ListenerContact &b) {
    const ContactRecord &left = a.record_;
    const ContactRecord &right = b.record_;
    if (left.self_ != right.self_) {
        return left.self_ < right.self_;
    }
    if (left.other_ != right.other_) {
        return left.other_ < right.other_;
    }
    if (left.time_ != right.time_) {
        return left.time_ < right.time_;
    }
    const bool leftHasFace = left.axis_ != kSweptAabbNoAxis;
    const bool rightHasFace = right.axis_ != kSweptAabbNoAxis;
    if (leftHasFace != rightHasFace) {
        return leftHasFace;
    }
    if (left.axis_ != right.axis_) {
        return left.axis_ < right.axis_;
    }
    return left.sign_ < right.sign_;
}
} // namespace detail

// Finds every contact of the update, files it in C_ContactBuffer and writes
// each listener's C_ContactEvent. A listener is a collider that carries
// C_ContactEvent; any collider whose layer accepts it can be hit.
//
// Every awake collider (one not declared C_Static) queries the collider index
// along its displacement since the previous update, so a fast body never
// passes through a thin one between two ticks, whichever of the two listens.
// The displacement is measured on C_WorldTransform, so it holds under a
// rotated or scaled parent and whatever moved the collider; a collider with no
// C_Velocity3D, and any collider's first tick, is not swept. A velocity-bearing
// collider moved by a direct write (a teleport) is swept along the jump. Two
// colliders declared C_Static are never tested against each other.
//
// Slot: after PROPAGATE_TRANSFORM and, when registered, BUILD_COLLIDER_INDEX;
// with no current index the system builds it. Nothing may write a collider's
// C_WorldTransform, box or layer between the build and this system, which
// assert builds check on every awake listener. It runs on the main thread, in
// its own pipeline group, and fans its queries out itself.
//
// The row tick writes every awake listener the index has seen before; endTick
// writes the rest by entity id: static listeners touched by this update or
// released by it, and listeners the index first saw this update. A listener
// created after the build is written from the next update on.
//
// `rows_` and `pairs_` count one dispatch's work, read after it through
// getSystemParams (docs/design/collision-broad-phase.md, "The measurement
// slice"). `rows_` is each awake record, each other row the index build
// visited when this dispatch ran it, and each listener without an awake record
// whose event was written. `pairs_` is each candidate pair swept.
template <> struct System<COLLISION_NOTE_PLATFORM> {
    // One executor's query scratch, padded to its own cache lines.
    struct alignas(64) WorkerScratch {
        std::vector<IRPrefab::Spatial::ColliderHit> hits_;
        std::vector<detail::ListenerContact> contacts_;
        std::vector<IREntity::EntityId> wakes_;
        std::uint64_t pairs_ = 0;
    };

#ifdef IR_RELEASE
    static constexpr bool kCheckListenerRows = false;
#else
    static constexpr bool kCheckListenerRows = true;
#endif

    // A query costs about a microsecond, far more than the row work the
    // default tuning is sized for.
    IRJob::ParallelTuning queryTuning_{
        .minItemsToParallelize_ = 512, .minChunk_ = 128, .tasksPerWorker_ = 4
    };
    C_ContactBuffer *buffer_ = nullptr;
    const C_ColliderIndex *index_ = nullptr;
    std::uint64_t rows_ = 0;
    std::uint64_t pairs_ = 0;
    std::vector<WorkerScratch> workers_;
    std::vector<detail::ListenerContact> contacts_;
    std::vector<detail::ContactGroup> groups_;
    // Index into groups_ per awake record, or kNoContactGroup.
    std::vector<std::uint32_t> groupByMover_;
    // Sorted ids of the listeners whose event the previous dispatch left
    // touching, or released by entity id: the ones that may need another write.
    std::vector<IREntity::EntityId> previousListeners_;
    std::vector<IREntity::EntityId> releasedListeners_;

    void beginTick() {
        IR_PROFILE_FUNCTION(IR_PROFILER_COLOR_UPDATE);
        buffer_ = &IREntity::singleton<C_ContactBuffer>();
        ++buffer_->tick_;
        const IRPrefab::ColliderIndex::BuildCounts build = IRPrefab::ColliderIndex::build();
        index_ = &IREntity::singleton<C_ColliderIndex>();
        rows_ = build.built_ ? build.rows_ : index_->movers_.size();
        queryMovers();
        mergeContacts();
        groupContacts();
    }

    void tick(
        const C_WorldTransform &transform,
        const C_ColliderIso3DAABB &collider,
        const C_CollisionLayer &layer,
        const C_ColliderMover &mover,
        C_ContactEvent &event
    ) {
        if (mover.tick_ != index_->tick_) {
            ++rows_;
            writeEvent(event, nullptr);
            return;
        }
        if constexpr (kCheckListenerRows) {
            checkListenerRow(transform, collider, layer, index_->movers_[mover.record_].record_);
        }
        const std::uint32_t group = groupByMover_[mover.record_];
        if (group == detail::kNoContactGroup) {
            writeEvent(event, nullptr);
            return;
        }
        groups_[group].written_ = true;
        writeEvent(event, &groups_[group]);
    }

    void endTick() {
        for (const detail::ContactGroup &group : groups_) {
            if (group.written_) {
                continue;
            }
            const auto event = IREntity::getComponentOptional<C_ContactEvent>(group.listener_);
            if (!event) {
                continue;
            }
            writeEvent(**event, &group);
            if (group.moverRecord_ == detail::kNoMoverRecord) {
                ++rows_;
            }
        }
        releaseUntouchedListeners();
        releaseFirstSeenListeners();
        rememberListeners();
    }

    static SystemId create() {
        IREntity::singletonEntity<C_ContactBuffer>();
        return registerSystem<
            COLLISION_NOTE_PLATFORM,
            const C_WorldTransform,
            const C_ColliderIso3DAABB,
            const C_CollisionLayer,
            const C_ColliderMover,
            C_ContactEvent,
            Exclude<C_Static>,
            Exclude<C_Sleeping>,
            MainThread>("CollisionNotePlatform");
    }

  private:
    void queryMovers() {
        const std::size_t slots = static_cast<std::size_t>(IRJob::workerCount()) + 1u;
        if (workers_.size() < slots) {
            workers_.resize(slots);
        }
        for (WorkerScratch &worker : workers_) {
            worker.contacts_.clear();
            worker.wakes_.clear();
            worker.pairs_ = 0;
        }
        IRJob::parallelForAutoGrain(
            static_cast<int>(index_->movers_.size()),
            [this](int begin, int end) {
                WorkerScratch &worker = workers_[static_cast<std::size_t>(IRJob::workerId())];
                for (int record = begin; record < end; ++record) {
                    queryMover(static_cast<std::uint32_t>(record), worker);
                }
            },
            queryTuning_
        );
        pairs_ = 0;
        std::vector<IREntity::EntityId> wakes;
        for (const WorkerScratch &worker : workers_) {
            pairs_ += worker.pairs_;
            wakes.insert(wakes.end(), worker.wakes_.begin(), worker.wakes_.end());
        }
        std::sort(wakes.begin(), wakes.end());
        wakes.erase(std::unique(wakes.begin(), wakes.end()), wakes.end());
        for (IREntity::EntityId sleeper : wakes) {
            IRPrefab::Collision::wake(sleeper);
        }
    }

    // A pair is found by one side only: by the awake one, and by the lower
    // entity id when both are awake.
    void queryMover(std::uint32_t moverRecord, WorkerScratch &worker) const {
        using namespace IRPrefab::ColliderIndex;
        const IRPrefab::Spatial::ColliderHit &mover = index_->movers_[moverRecord];
        const IRPrefab::Spatial::ColliderRecord &self = mover.record_;
        if ((self.flags_ & kSolid) == 0u) {
            return;
        }
        const bool selfListens = (self.flags_ & kListener) != 0u;
        const std::uint32_t required = selfListens ? kSolid : kSolid | kListener;
        index_->grid_.query(detail::contactQuery(mover), worker.hits_, required);
        for (const IRPrefab::Spatial::ColliderHit &hit : worker.hits_) {
            const IRPrefab::Spatial::ColliderRecord &other = hit.record_;
            if ((other.flags_ & required) != required || (other.mask_ & self.layer_) == 0u) {
                continue;
            }
            const bool otherAwake = (other.flags_ & kAwake) != 0u;
            const bool selfIsLower = self.id_ < other.id_;
            if (otherAwake && !selfIsLower) {
                continue;
            }
            ++worker.pairs_;
            const SweptAabbHit touch =
                selfIsLower ? detail::sweptPairHit(mover, hit) : detail::sweptPairHit(hit, mover);
            if (!touch.hit_) {
                continue;
            }
            if ((other.flags_ & kSleeper) != 0u) {
                IRPrefab::Spatial::ColliderBox start = self.box_;
                start.min_ -= mover.displacement_;
                start.max_ -= mover.displacement_;
                if (IRPrefab::ColliderIndex::detail::boxesOpenOverlap(start, other.box_) ||
                    touch.axis_ != kSweptAabbNoAxis) {
                    worker.wakes_.push_back(other.id_);
                }
            }
            const float time = touch.fraction_ - 1.0f;
            const int selfSign = selfIsLower ? touch.sign_ : -touch.sign_;
            if (selfListens) {
                worker.contacts_.push_back(
                    detail::ListenerContact{
                        ContactRecord{
                            self.id_,
                            other.id_,
                            time,
                            touch.axis_,
                            selfSign,
                            self.layer_,
                            other.layer_
                        },
                        moverRecord
                    }
                );
            }
            if ((other.flags_ & kListener) != 0u) {
                worker.contacts_.push_back(
                    detail::ListenerContact{
                        ContactRecord{
                            other.id_,
                            self.id_,
                            time,
                            touch.axis_,
                            -selfSign,
                            other.layer_,
                            self.layer_
                        },
                        otherAwake ? hit.moverIndex_ : detail::kNoMoverRecord
                    }
                );
            }
        }
    }

    // The detection's contacts and the response's pending ones, one per ordered
    // pair, sorted by listener, time and other entity.
    void mergeContacts() {
        contacts_.clear();
        for (const WorkerScratch &worker : workers_) {
            contacts_.insert(contacts_.end(), worker.contacts_.begin(), worker.contacts_.end());
        }
        // The detection files a pair once, so only a pending record can repeat one.
        if (appendPendingContacts()) {
            std::sort(contacts_.begin(), contacts_.end(), detail::contactPairLess);
            contacts_.erase(
                std::unique(
                    contacts_.begin(),
                    contacts_.end(),
                    [](const detail::ListenerContact &a, const detail::ListenerContact &b) {
                        return a.record_.self_ == b.record_.self_ &&
                               a.record_.other_ == b.record_.other_;
                    }
                ),
                contacts_.end()
            );
        }
        std::sort(contacts_.begin(), contacts_.end(), detail::contactTimeLess);
        buffer_->records_.clear();
        buffer_->records_.reserve(contacts_.size());
        for (const detail::ListenerContact &contact : contacts_) {
            buffer_->records_.push_back(contact.record_);
        }
    }

    // Takes the contacts COLLISION_RESPONSE resolved in the previous update,
    // dropping one whose listener or other entity is gone. Returns whether any
    // was added.
    bool appendPendingContacts() {
        const std::size_t detected = contacts_.size();
        for (const ContactRecord &record : buffer_->responsePending_) {
            if (!IREntity::entityExists(record.other_) ||
                !IREntity::getComponentOptional<C_ContactEvent>(record.self_)) {
                continue;
            }
            const auto mover = IREntity::getComponentOptional<C_ColliderMover>(record.self_);
            const bool current = mover && (*mover)->tick_ == index_->tick_;
            contacts_.push_back(
                detail::ListenerContact{
                    record,
                    current ? (*mover)->record_ : detail::kNoMoverRecord
                }
            );
        }
        buffer_->responsePending_.clear();
        return contacts_.size() > detected;
    }

    void groupContacts() {
        groups_.clear();
        groupByMover_.assign(index_->movers_.size(), detail::kNoContactGroup);
        for (std::uint32_t first = 0; first < contacts_.size();) {
            const IREntity::EntityId listener = contacts_[first].record_.self_;
            std::uint32_t moverRecord = detail::kNoMoverRecord;
            std::uint32_t end = first;
            while (end < contacts_.size() && contacts_[end].record_.self_ == listener) {
                moverRecord = IRMath::min(moverRecord, contacts_[end].moverRecord_);
                ++end;
            }
            if (moverRecord != detail::kNoMoverRecord) {
                groupByMover_[moverRecord] = static_cast<std::uint32_t>(groups_.size());
            }
            groups_.push_back(
                detail::ContactGroup{listener, moverRecord, first, end - first, false}
            );
            first = end;
        }
    }

    // Ages the event by one update and gives it `group`, or no contact for null.
    void writeEvent(C_ContactEvent &event, const detail::ContactGroup *group) const {
        event.wasTouching_ = event.touching_;
        event.touching_ = group != nullptr;
        event.entered_ = event.touching_ && !event.wasTouching_;
        event.stayed_ = event.touching_ && event.wasTouching_;
        event.exited_ = !event.touching_ && event.wasTouching_;
        event.tick_ = buffer_->tick_;
        if (group == nullptr) {
            event.otherEntity_ = IREntity::kNullEntity;
            event.normal_ = vec3(0.0f);
            event.first_ = 0;
            event.count_ = 0;
            event.time_ = 0.0f;
            return;
        }
        const ContactRecord &primary = buffer_->records_[group->first_];
        event.otherEntity_ = primary.other_;
        event.normal_ = detail::contactNormal(primary.axis_, primary.sign_);
        event.first_ = group->first_;
        event.count_ = group->count_;
        event.time_ = primary.time_;
    }

    static void checkListenerRow(
        const C_WorldTransform &transform,
        const C_ColliderIso3DAABB &collider,
        const C_CollisionLayer &layer,
        const IRPrefab::Spatial::ColliderRecord &record
    ) {
        [[maybe_unused]] const IRPrefab::Spatial::ColliderBox box =
            IRPrefab::ColliderIndex::detail::worldBox(transform, collider);
        IR_ASSERT(
            record.box_.min_ == box.min_ && record.box_.max_ == box.max_ &&
                record.layer_ == layer.layer_ && record.mask_ == layer.collidesWithMask_ &&
                ((record.flags_ & IRPrefab::ColliderIndex::kSolid) != 0u) == layer.isSolid_,
            "Collision listener row differs from its collider index record: a system wrote its "
            "transform, box or layer between the index build and COLLISION_NOTE_PLATFORM"
        );
    }

    bool touchedNow(IREntity::EntityId listener) const {
        const auto found = std::lower_bound(
            groups_.begin(),
            groups_.end(),
            listener,
            [](const detail::ContactGroup &group, IREntity::EntityId id) {
                return group.listener_ < id;
            }
        );
        return found != groups_.end() && found->listener_ == listener;
    }

    // Writes no contact to a listener this dispatch has not written yet.
    // Returns whether it wrote.
    bool releaseListener(IREntity::EntityId listener) {
        const auto event = IREntity::getComponentOptional<C_ContactEvent>(listener);
        if (!event || (*event)->tick_ == buffer_->tick_) {
            return false;
        }
        writeEvent(**event, nullptr);
        if ((*event)->exited_) {
            releasedListeners_.push_back(listener);
        }
        return true;
    }

    void releaseUntouchedListeners() {
        releasedListeners_.clear();
        std::size_t group = 0;
        for (const IREntity::EntityId listener : previousListeners_) {
            while (group < groups_.size() && groups_[group].listener_ < listener) {
                ++group;
            }
            if (group == groups_.size() || groups_[group].listener_ != listener) {
                rows_ += releaseListener(listener) ? 1u : 0u;
            }
        }
    }

    // A listener built touching (`C_ContactEvent{true}`) or just declared
    // static holds an event no row tick writes; its first filing releases it.
    void releaseFirstSeenListeners() {
        using IRPrefab::ColliderIndex::kListener;
        for (const IRPrefab::Spatial::ColliderRecord &filed : index_->adopted_) {
            if ((filed.flags_ & kListener) != 0u && !touchedNow(filed.id_)) {
                rows_ += releaseListener(filed.id_) ? 1u : 0u;
            }
        }
        for (std::size_t node = 0; node < index_->moverNodes_.size(); ++node) {
            const ColliderIndexMoverNode &movers = index_->moverNodes_[node];
            if (movers.movers_ != nullptr || (movers.flags_ & kListener) == 0u) {
                continue;
            }
            const std::uint32_t end =
                movers.firstRecord_ + static_cast<std::uint32_t>(index_->moverNodeLengths_[node]);
            for (std::uint32_t record = movers.firstRecord_; record < end; ++record) {
                if (groupByMover_[record] == detail::kNoContactGroup) {
                    releaseListener(index_->movers_[record].record_.id_);
                }
            }
        }
    }

    void rememberListeners() {
        previousListeners_.clear();
        for (const detail::ContactGroup &group : groups_) {
            previousListeners_.push_back(group.listener_);
        }
        if (releasedListeners_.empty()) {
            return;
        }
        previousListeners_
            .insert(previousListeners_.end(), releasedListeners_.begin(), releasedListeners_.end());
        std::sort(previousListeners_.begin(), previousListeners_.end());
    }
};

} // namespace IRSystem

#endif /* SYSTEM_COLLISION_NOTE_PLATFORM_H */
