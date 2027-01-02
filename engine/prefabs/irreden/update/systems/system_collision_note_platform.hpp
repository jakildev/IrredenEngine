#ifndef SYSTEM_COLLISION_NOTE_PLATFORM_H
#define SYSTEM_COLLISION_NOTE_PLATFORM_H

#include <irreden/ir_system.hpp>
#include <irreden/ir_entity.hpp>
#include <irreden/ir_job.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_profile.hpp>
#include <irreden/math/physics.hpp>

#include <irreden/entity/components/component_world_transform.hpp>
#include <irreden/system/cadence_class_tags.hpp>
#include <irreden/system/components/component_static.hpp>
#include <irreden/update/collider_index.hpp>
#include <irreden/update/components/component_body_contact_response.hpp>
#include <irreden/update/components/component_collider_index.hpp>
#include <irreden/update/components/component_collider_iso3d_aabb.hpp>
#include <irreden/update/components/component_collider_mover.hpp>
#include <irreden/update/components/component_collision_layer.hpp>
#include <irreden/update/components/component_collision_response.hpp>
#include <irreden/update/components/component_contact_buffer.hpp>
#include <irreden/update/components/component_contact_event.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <limits>
#include <span>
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

// No cadence class: the contact does not stand on that system's account.
inline constexpr CadenceClassId kNoClock = std::numeric_limits<CadenceClassId>::max();

// A contact between two filed colliders. It stands until a test of the pair
// finds it gone or a collider leaves the index. `detection_` and `response_`
// are the cadence classes whose next dispatch of this system and of
// COLLISION_RESPONSE tests the pair, each set while that system's last test
// found the contact. A dormant contact has no awake collider and is tested by
// neither.
struct StandingContact {
    HeldContactPair pair_;
    bool listensA_ = false;
    bool listensB_ = false;
    bool dormant_ = false;
    CadenceClassId detection_ = kNoClock;
    CadenceClassId response_ = kNoClock;
};

inline bool standingContactLess(const StandingContact &left, const StandingContact &right) {
    return left.pair_.a_ < right.pair_.a_ ||
           (left.pair_.a_ == right.pair_.a_ && left.pair_.b_ < right.pair_.b_);
}

inline bool sameContact(const StandingContact &left, const StandingContact &right) {
    return left.pair_.a_ == right.pair_.a_ && left.pair_.b_ == right.pair_.b_;
}

// One listening side of a contact this update did not test.
struct HeldListener {
    IREntity::EntityId listener_;
    IREntity::EntityId other_;
    bool dormant_;
};

inline bool heldListenerLess(const HeldListener &left, const HeldListener &right) {
    return left.listener_ < right.listener_ ||
           (left.listener_ == right.listener_ && left.other_ < right.other_);
}

// A static listener first filed while `untested_` classes of colliders had no
// test due: its first event waits for them.
struct FirstSightListener {
    IREntity::EntityId listener_;
    std::uint8_t untested_;
};

// What the collision systems make of an entity now.
struct ColliderState {
    bool filed_ = false;
    bool awake_ = false;
    bool sleeping_ = false;
    bool body_ = false;
    bool bodyContact_ = false;
    bool sampled_ = false;
    CadenceClassId class_ = kDefaultCadenceClass;
};

// How a pair of awake colliders is tested from the side of one of them.
enum class PairTest : std::uint8_t {
    // One clock: the lower id tests the pair, both motions swept.
    BOTH_SWEPT,
    // The other collider is of a slower class: a box at its last sample.
    OTHER_HELD,
    // The other collider is of a faster class, and its own query tests the
    // pair.
    OTHER_TESTS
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
// along its displacement since it was last sampled, so a fast body never
// passes through a thin one between two ticks, whichever of the two listens.
// The displacement is measured on C_WorldTransform, so it holds under a
// rotated or scaled parent and whatever moved the collider; a collider with no
// C_Velocity3D, and any collider's first tick, is not swept. A velocity-bearing
// collider moved by a direct write (a teleport) is swept along the jump. Two
// colliders declared C_Static are never tested against each other.
//
// Cadence classes (docs/design/cadence-classes.md): a collider is sampled, and
// its pairs tested, in the updates its class is due in. In a pair of two
// classes only the faster one's motion is swept; the slower one is a box at its
// last sample. A contact stands from one test of its pair to the next. Its
// listener's event is written in the update that tested the pair, whatever the
// listener's class, its `entered_` and `exited_` are cleared in the update
// after, and `touching_` stands until the next test.
//
// The class 0 dispatch does the work of every due class, since the buffer is
// one sorted range per update and a class no listener is in gets no dispatch.
// The dispatch of a class above 0 writes the events of its rows.
//
// Slot: after PROPAGATE_TRANSFORM and, when registered, BUILD_COLLIDER_INDEX;
// with no current index the system builds it. Nothing may write a collider's
// C_WorldTransform, box or layer between the build and this system, which
// assert builds check on every awake listener. It runs on the main thread, in
// its own pipeline group, and fans its queries out itself.
//
// The row tick writes every awake listener the index has seen before; class 0's
// endTick writes the rest by entity id: static listeners, and listeners whose
// class is not due, touched by this update or released by it, and listeners the
// index first saw this update. A listener
// created after the build is written from the next update on.
//
// `rows_` and `pairs_` count one update's work, read after it through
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
    static constexpr bool kCadenceClassed = true;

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
    // Index into groups_ per sampled collider, or kNoContactGroup.
    std::vector<std::uint32_t> groupByMover_;

  private:
    // The class being dispatched.
    CadenceClassId m_class_ = kDefaultCadenceClass;
    // By the testing collider's class, then the other's.
    std::array<std::array<detail::PairTest, kCadenceClassCount>, kCadenceClassCount> m_pairTests_{};
    // The updates one class's sweep covers: the scale of its contacts' times.
    std::array<float, kCadenceClassCount> m_sweepTicks_{};
    // One bit per class: whose pairs this update tests, and whose bodies
    // COLLISION_RESPONSE resolved since the last update. A class out of
    // collision is in both, so a contact on its clock does not outlive it.
    std::uint8_t m_tested_ = 0;
    std::uint8_t m_resolved_ = 0;
    std::uint8_t m_previousFresh_ = 0;
    // Whether this update's build, and the last update's, sampled a collider of
    // a class above 0.
    bool m_otherClassesSampled_ = false;
    bool m_otherClassesWereSampled_ = false;

    // The contacts the next update does not test again, sorted by pair. One it
    // does, a contact on class 0's detection alone, is in `m_previousContacts_`
    // only, so an update that changes no standing contact sorts no pairs.
    std::vector<detail::StandingContact> m_standing_;
    std::vector<detail::StandingContact> m_nextStanding_;
    std::vector<detail::StandingContact> m_found_;
    std::vector<detail::StandingContact> m_previousFound_;
    std::vector<detail::ListenerContact> m_previousContacts_;
    // Whether the last update found a contact of `m_standing_`: the next one
    // lists it as held.
    bool m_standingFound_ = false;
    // One bit per class with a contact on its clock.
    std::uint8_t m_standingDetection_ = 0;
    std::uint8_t m_standingResponse_ = 0;
    std::vector<detail::HeldListener> m_heldListeners_;
    std::vector<detail::HeldListener> m_otherHeldListeners_;
    std::vector<std::int8_t> m_nodeWrites_;

  public:
    std::vector<IREntity::EntityId> contactChanges_;

  private:
    CadenceClassTags m_classTags_{};

    // Listeners whose last write set `entered_` or `exited_` and that no row
    // tick is due to write next update.
    std::vector<IREntity::EntityId> m_edges_;
    // Listeners endTick settles by entity id.
    std::vector<IREntity::EntityId> m_unsettled_;
    std::vector<detail::FirstSightListener> m_firstSight_;

  public:
    void beginTick() {
        m_class_ = dispatchClass(COLLISION_NOTE_PLATFORM);
        if (m_class_ != kDefaultCadenceClass) {
            // A row notes at most one edge, and only with a record of the
            // current build. The bound is every record and not this class's
            // range: a row can join the class, or start to listen, after the
            // build.
            m_edges_.reserve(m_edges_.size() + index_->movers_.size());
            return;
        }
        IR_PROFILE_FUNCTION(IR_PROFILER_COLOR_UPDATE);
        buffer_ = &IREntity::singleton<C_ContactBuffer>();
        ++buffer_->tick_;
        const IRPrefab::ColliderIndex::BuildCounts build = IRPrefab::ColliderIndex::build();
        C_ColliderIndex &index = IREntity::singleton<C_ColliderIndex>();
        index_ = &index;
        m_classTags_ = CadenceClassTags::find();
        contactChanges_.clear();
        contactChanges_.swap(index.contactChanged_);
        sortUnique(contactChanges_);
        rows_ = build.built_ ? build.rows_ : index_->movers_.size();
        planPairTests();
        queryMovers();
        m_previousContacts_.swap(contacts_);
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
        const IRPrefab::Spatial::ColliderRecord &record = index_->movers_[mover.record_].record_;
        if constexpr (kCheckListenerRows) {
            checkListenerRow(transform, collider, layer, record);
        }
        const std::uint32_t group = groupByMover_[mover.record_];
        if (group == detail::kNoContactGroup) {
            writeUntouched(record.id_, event);
        } else {
            groups_[group].written_ = true;
            writeEvent(event, &groups_[group]);
        }
        // Class 0's rows are written again next update; another class's edge
        // would stand until the class is next due.
        if (m_class_ != kDefaultCadenceClass) {
            noteEdge(record.id_, event);
        }
    }

    void endTick() {
        if (m_class_ != kDefaultCadenceClass) {
            return;
        }
        m_unsettled_.insert(m_unsettled_.end(), m_edges_.begin(), m_edges_.end());
        m_edges_.clear();
        m_nodeWrites_.assign(index_->moverNodes_.size(), -1);
        for (const detail::ContactGroup &group : groups_) {
            if (group.written_ || writtenByMoverRow(group)) {
                continue;
            }
            const auto event = IREntity::getComponentOptional<C_ContactEvent>(group.listener_);
            if (!event) {
                continue;
            }
            writeEvent(**event, &group);
            noteEdge(group.listener_, **event);
            if (group.moverRecord_ == detail::kNoMoverRecord) {
                ++rows_;
            }
        }
        sortUnique(m_unsettled_);
        for (const IREntity::EntityId listener : m_unsettled_) {
            rows_ += settleListener(listener) ? 1u : 0u;
        }
        m_unsettled_.clear();
        clearEdgesOfChangedRows();
        settleFirstSeenListeners();
    }

    static SystemId create() {
        IREntity::singletonEntity<C_ContactBuffer>();
        const SystemId id = registerSystem<
            COLLISION_NOTE_PLATFORM,
            const C_WorldTransform,
            const C_ColliderIso3DAABB,
            const C_CollisionLayer,
            const C_ColliderMover,
            C_ContactEvent,
            Exclude<C_Static>,
            Exclude<C_Sleeping>,
            MainThread>("CollisionNotePlatform");
        IRPrefab::Collision::applyClassCollides(id);
        return id;
    }

  private:
    static void sortUnique(std::vector<IREntity::EntityId> &ids) {
        std::sort(ids.begin(), ids.end());
        ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
    }

    static bool holds(std::uint8_t classes, CadenceClassId cls) {
        return (classes & IRPrefab::ColliderIndex::classBit(cls)) != 0u;
    }

    void planPairTests() {
        m_tested_ = index_->freshClasses_ | index_->disabledClasses_;
        m_resolved_ = m_previousFresh_ | index_->disabledClasses_;
        m_previousFresh_ = index_->freshClasses_;
        m_otherClassesWereSampled_ = m_otherClassesSampled_;
        m_otherClassesSampled_ = index_->classBegin_[1] != index_->movers_.size();
        for (CadenceClassId self = 0; self < kCadenceClassCount; ++self) {
            m_sweepTicks_[self] =
                self == kDefaultCadenceClass
                    ? 1.0f
                    : IRMath::max(
                          1.0f,
                          static_cast<float>(cadenceClassTicks(IRTime::Events::UPDATE, self))
                      );
            for (CadenceClassId other = 0; other < kCadenceClassCount; ++other) {
                const bool oneClock = self == other || (holds(index_->freshClasses_, other) &&
                                                        getCadenceClassCadence(self) ==
                                                            getCadenceClassCadence(other));
                m_pairTests_[self][other] = oneClock ? detail::PairTest::BOTH_SWEPT
                                            : IRPrefab::ColliderIndex::fasterClass(self, other)
                                                ? detail::PairTest::OTHER_HELD
                                                : detail::PairTest::OTHER_TESTS;
            }
        }
    }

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

    // A pair is found by one side only: by the awake one, and when both are
    // awake by the one of the faster class, or of one clock by the lower
    // entity id.
    void queryMover(std::uint32_t moverRecord, WorkerScratch &worker) const {
        using namespace IRPrefab::ColliderIndex;
        const IRPrefab::Spatial::ColliderHit &mover = index_->movers_[moverRecord];
        const IRPrefab::Spatial::ColliderRecord &self = mover.record_;
        if ((self.flags_ & kSolid) == 0u) {
            return;
        }
        const bool selfListens = (self.flags_ & kListener) != 0u;
        const std::uint32_t required = selfListens ? kSolid : kSolid | kListener;
        const CadenceClassId selfClass = recordClass(self);
        IRPrefab::ColliderIndex::detail::queryColliders(
            *index_,
            detail::contactQuery(mover),
            worker.hits_,
            required
        );
        for (IRPrefab::Spatial::ColliderHit &hit : worker.hits_) {
            const IRPrefab::Spatial::ColliderRecord &other = hit.record_;
            if ((other.flags_ & required) != required || (other.mask_ & self.layer_) == 0u) {
                continue;
            }
            const bool otherAwake = (other.flags_ & kAwake) != 0u;
            const bool selfIsLower = self.id_ < other.id_;
            CadenceClassId clock = selfClass;
            bool otherSampled = false;
            if (otherAwake) {
                const CadenceClassId otherClass = recordClass(other);
                const detail::PairTest test = m_pairTests_[selfClass][otherClass];
                if (test == detail::PairTest::OTHER_TESTS ||
                    (test == detail::PairTest::BOTH_SWEPT && !selfIsLower)) {
                    continue;
                }
                if (test == detail::PairTest::OTHER_HELD) {
                    hit.displacement_ = vec3(0.0f);
                } else {
                    clock = IRMath::min(selfClass, otherClass);
                }
                otherSampled = holds(index_->freshClasses_, otherClass);
            }
            ++worker.pairs_;
            const SweptAabbHit touch =
                selfIsLower ? detail::sweptPairHit(mover, hit) : detail::sweptPairHit(hit, mover);
            if (!touch.hit_) {
                continue;
            }
            // COLLISION_RESPONSE decides whether one responding body wakes
            // another: gravity alone presses a body into the one it rests on.
            if ((other.flags_ & kSleeper) != 0u && !bodiesRespond(self, other)) {
                IRPrefab::Spatial::ColliderBox start = self.box_;
                start.min_ -= mover.displacement_;
                start.max_ -= mover.displacement_;
                if (IRPrefab::ColliderIndex::detail::boxesOpenOverlap(start, other.box_) ||
                    touch.axis_ != kSweptAabbNoAxis) {
                    worker.wakes_.push_back(other.id_);
                }
            }
            const float time = m_sweepTicks_[clock] * (touch.fraction_ - 1.0f);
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
                            other.layer_,
                            clock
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
                            self.layer_,
                            clock
                        },
                        otherSampled ? hit.moverIndex_ : detail::kNoMoverRecord
                    }
                );
            }
        }
    }

    // Files the detection's contacts and the response's pending ones, one per
    // ordered pair, sorted by listener, time and other entity, and carries the
    // standing contacts over them.
    void mergeContacts() {
        contacts_.clear();
        for (const WorkerScratch &worker : workers_) {
            contacts_.insert(contacts_.end(), worker.contacts_.begin(), worker.contacts_.end());
        }
        const std::size_t detected = contacts_.size();
        const bool pending = appendPendingContacts();
        if (!pending) {
            std::sort(contacts_.begin(), contacts_.end(), detail::contactTimeLess);
        }
        if (!pending && standingUntouched()) {
            buffer_->heldPairsChanged_ = !m_previousContacts_.empty();
            queueReleasedByIdListeners();
        } else {
            if (pending) {
                collectFoundPairs(detected);
            } else {
                deriveFoundPairs();
            }
            updateStandingContacts();
        }
        // The detection files a pair once, so only a pending record can repeat one.
        if (pending) {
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
        if (pending) {
            std::sort(contacts_.begin(), contacts_.end(), detail::contactTimeLess);
        }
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

    static detail::StandingContact foundPair(const ContactRecord &record, bool byResponse) {
        detail::StandingContact contact;
        if (record.self_ < record.other_) {
            contact.pair_ =
                HeldContactPair{record.self_, record.other_, record.selfLayer_, record.otherLayer_};
            contact.listensA_ = true;
        } else {
            contact.pair_ =
                HeldContactPair{record.other_, record.self_, record.otherLayer_, record.selfLayer_};
            contact.listensB_ = true;
        }
        (byResponse ? contact.response_ : contact.detection_) = record.clock_;
        return contact;
    }

    // The pairs of `contacts_`, whose first `detected` entries this dispatch's
    // queries found.
    void collectFoundPairs(std::size_t detected) {
        m_found_.clear();
        m_found_.reserve(contacts_.size());
        for (std::size_t i = 0; i < contacts_.size(); ++i) {
            m_found_.push_back(foundPair(contacts_[i].record_, i >= detected));
        }
        mergePairs(m_found_);
    }

    // Derives pair order from contacts already grouped by listener. A lower-id
    // listener's run only needs ordering by its counterpart; higher-id
    // listeners form the other sorted half.
    void deriveFoundPairs() {
        m_found_.clear();
        m_found_.reserve(contacts_.size());
        m_previousFound_.clear();
        for (std::size_t first = 0; first < contacts_.size();) {
            const IREntity::EntityId listener = contacts_[first].record_.self_;
            const std::size_t lowerBegin = m_found_.size();
            std::size_t end = first;
            while (end < contacts_.size() && contacts_[end].record_.self_ == listener) {
                const detail::StandingContact pair = foundPair(contacts_[end].record_, false);
                (listener == pair.pair_.a_ ? m_found_ : m_previousFound_).push_back(pair);
                ++end;
            }
            std::sort(
                m_found_.begin() + static_cast<std::ptrdiff_t>(lowerBegin),
                m_found_.end(),
                detail::standingContactLess
            );
            first = end;
        }
        std::sort(m_previousFound_.begin(), m_previousFound_.end(), detail::standingContactLess);
        const auto middle = static_cast<std::ptrdiff_t>(m_found_.size());
        m_found_.insert(m_found_.end(), m_previousFound_.begin(), m_previousFound_.end());
        std::inplace_merge(
            m_found_.begin(),
            m_found_.begin() + middle,
            m_found_.end(),
            detail::standingContactLess
        );
        joinPairs(m_found_);
        if constexpr (kCheckListenerRows) {
            IR_ASSERT(
                std::is_sorted(m_found_.begin(), m_found_.end(), detail::standingContactLess),
                "Derived collision pairs are not in canonical pair order"
            );
        }
    }

    // The last update's contacts on class 0's detection alone. A pair that is
    // also in `m_standing_` is dropped for its entry there.
    void collectPreviousPairs() {
        m_previousFound_.clear();
        for (const detail::ListenerContact &contact : m_previousContacts_) {
            if (contact.record_.clock_ == kDefaultCadenceClass) {
                m_previousFound_.push_back(foundPair(contact.record_, false));
            }
        }
        mergePairs(m_previousFound_);
        std::erase_if(m_previousFound_, [this](const detail::StandingContact &contact) {
            return std::binary_search(
                m_standing_.begin(),
                m_standing_.end(),
                contact,
                detail::standingContactLess
            );
        });
    }

    // Sorts by pair and joins the entries of one pair.
    static void mergePairs(std::vector<detail::StandingContact> &pairs) {
        std::sort(pairs.begin(), pairs.end(), detail::standingContactLess);
        joinPairs(pairs);
    }

    static void joinPairs(std::vector<detail::StandingContact> &pairs) {
        std::size_t out = 0;
        for (const detail::StandingContact &contact : pairs) {
            if (out == 0 || !detail::sameContact(pairs[out - 1], contact)) {
                pairs[out++] = contact;
                continue;
            }
            detail::StandingContact &merged = pairs[out - 1];
            merged.listensA_ = merged.listensA_ || contact.listensA_;
            merged.listensB_ = merged.listensB_ || contact.listensB_;
            merged.detection_ = IRMath::min(merged.detection_, contact.detection_);
            merged.response_ = IRMath::min(merged.response_, contact.response_);
        }
        pairs.resize(out);
    }

    // Whether this update tested class 0's pairs alone, no collider changed,
    // and every standing contact is listed as held and is none of those pairs.
    // Then the held lists stay as they are, and the last update's other
    // contacts were all tested again.
    bool standingUntouched() const {
        return contactChanges_.empty() && index_->disabledClasses_ == 0u &&
               !m_otherClassesSampled_ && !m_standingFound_ &&
               (m_standingDetection_ & m_tested_) == 0u && m_standingResponse_ == 0u;
    }

    // This update may have released a listener of the last update's contacts
    // that no class 0 row tick writes: one without a record then, or one of a
    // class that was sampled then and is not now.
    void queueReleasedByIdListeners() {
        for (const detail::ListenerContact &contact : m_previousContacts_) {
            if (m_otherClassesWereSampled_ || contact.moverRecord_ == detail::kNoMoverRecord) {
                m_unsettled_.push_back(contact.record_.self_);
            }
        }
    }

    bool endpointChanged(const detail::StandingContact &contact) const {
        return !contactChanges_.empty() && (std::binary_search(
                                                contactChanges_.begin(),
                                                contactChanges_.end(),
                                                contact.pair_.a_
                                            ) ||
                                            std::binary_search(
                                                contactChanges_.begin(),
                                                contactChanges_.end(),
                                                contact.pair_.b_
                                            ));
    }

    detail::ColliderState colliderState(IREntity::EntityId entity) const {
        IREntity::EntityManager &entities = IREntity::getEntityManager();
        const IREntity::EntityRecord *record = entities.findRecord(entity);
        if (record == nullptr || record->archetypeNode == nullptr) {
            return {};
        }
        return colliderState(record->archetypeNode);
    }

    detail::ColliderState colliderState(const IREntity::ArchetypeNode *node) const {
        detail::ColliderState state;
        IREntity::EntityManager &entities = IREntity::getEntityManager();
        using IRPrefab::ColliderIndex::detail::nodeHas;
        state.sleeping_ = nodeHas(node, entities.findComponentType<C_Sleeping>());
        state.awake_ = !state.sleeping_ && !nodeHas(node, entities.findComponentType<C_Static>());
        state.class_ = m_classTags_.classOf(node->type_);
        state.filed_ = nodeHas(node, entities.findComponentType<C_WorldTransform>()) &&
                       nodeHas(node, entities.findComponentType<C_ColliderIso3DAABB>()) &&
                       nodeHas(node, entities.findComponentType<C_CollisionLayer>()) &&
                       !(state.awake_ && holds(index_->disabledClasses_, state.class_));
        state.body_ = nodeHas(node, entities.findComponentType<C_CollisionResponse>());
        state.bodyContact_ =
            state.body_ && nodeHas(node, entities.findComponentType<C_BodyContactResponse>());
        state.sampled_ = nodeHas(node, entities.findComponentType<C_ColliderMover>());
        return state;
    }

    bool writtenByMoverRow(const detail::ContactGroup &group) {
        if (group.moverRecord_ == detail::kNoMoverRecord) {
            return false;
        }
        const auto &nodes = index_->moverNodes_;
        auto after = std::upper_bound(
            nodes.begin(),
            nodes.end(),
            group.moverRecord_,
            [](std::uint32_t record, const ColliderIndexMoverNode &node) {
                return record < node.firstRecord_;
            }
        );
        if (after == nodes.begin()) {
            return writtenByRow(colliderState(group.listener_));
        }
        --after;
        const std::size_t nodeIndex = static_cast<std::size_t>(std::distance(nodes.begin(), after));
        const std::uint32_t row = group.moverRecord_ - after->firstRecord_;
        const bool rowStillMatches =
            row < static_cast<std::uint32_t>(index_->moverNodeLengths_[nodeIndex]) &&
            row < static_cast<std::uint32_t>(after->node_->length_) &&
            IRPrefab::ColliderIndex::detail::rowEntity(after->node_, static_cast<int>(row)) ==
                group.listener_;
        if (!rowStillMatches) {
            return writtenByRow(colliderState(group.listener_));
        }
        std::int8_t &cached = m_nodeWrites_[nodeIndex];
        if (cached < 0) {
            cached = writtenByRow(colliderState(after->node_)) ? 1 : 0;
        }
        const bool written = cached != 0;
        if constexpr (kCheckListenerRows) {
            IR_ASSERT(
                written == writtenByRow(colliderState(group.listener_)),
                "Collision listener mover row disagrees with its current entity state"
            );
        }
        return written;
    }

    // Puts an untested contact on the clocks its colliders are on now. Returns
    // false when it has ended: a collider is gone, both are static, or the
    // classes that could still hold it have just been tested.
    bool rehome(detail::StandingContact &contact) const {
        const detail::ColliderState a = colliderState(contact.pair_.a_);
        const detail::ColliderState b = colliderState(contact.pair_.b_);
        const bool detected = contact.dormant_ || contact.detection_ != detail::kNoClock;
        const bool resolved = contact.dormant_ || contact.response_ != detail::kNoClock;
        contact.dormant_ = false;
        contact.detection_ = detail::kNoClock;
        contact.response_ = detail::kNoClock;
        if (!a.filed_ || !b.filed_) {
            return false;
        }
        if (!a.awake_ && !b.awake_) {
            contact.dormant_ = a.sleeping_ || b.sleeping_;
            return contact.dormant_;
        }
        using IRPrefab::ColliderIndex::fasterClass;
        const CadenceClassId clock = !a.awake_                         ? b.class_
                                     : !b.awake_                       ? a.class_
                                     : fasterClass(a.class_, b.class_) ? a.class_
                                                                       : b.class_;
        if (detected && !holds(m_tested_, clock)) {
            contact.detection_ = clock;
        }
        // Bodies that respond to each other are resolved whenever the faster
        // class of the awake ones is due.
        const bool respond = a.bodyContact_ && b.bodyContact_;
        const bool second =
            respond ? !a.awake_ || (b.awake_ && fasterClass(b.class_, a.class_)) : !a.body_;
        const detail::ColliderState &body = second ? b : a;
        if (resolved && body.body_ && body.awake_ && !holds(m_resolved_, body.class_)) {
            contact.response_ = body.class_;
        }
        return contact.detection_ != detail::kNoClock || contact.response_ != detail::kNoClock;
    }

    void queueListeners(const detail::StandingContact &contact) {
        if (contact.listensA_) {
            m_unsettled_.push_back(contact.pair_.a_);
        }
        if (contact.listensB_) {
            m_unsettled_.push_back(contact.pair_.b_);
        }
    }

    // Drops the clocks that have just tested `contact` without finding it.
    void dropTestedClocks(detail::StandingContact &contact) const {
        if (contact.detection_ != detail::kNoClock && holds(m_tested_, contact.detection_)) {
            contact.detection_ = detail::kNoClock;
        }
        if (contact.response_ != detail::kNoClock && holds(m_resolved_, contact.response_)) {
            contact.response_ = detail::kNoClock;
        }
    }

    void holdContact(const detail::StandingContact &contact) {
        m_nextStanding_.push_back(contact);
        buffer_->heldPairs_.push_back(contact.pair_);
        if (contact.listensA_) {
            m_heldListeners_.push_back({contact.pair_.a_, contact.pair_.b_, contact.dormant_});
        }
        if (contact.listensB_) {
            m_otherHeldListeners_.push_back({contact.pair_.b_, contact.pair_.a_, contact.dormant_});
        }
    }

    void keepFoundContact(
        const detail::StandingContact &found, const detail::StandingContact *previous
    ) {
        detail::StandingContact contact = found;
        if (previous != nullptr) {
            detail::StandingContact kept = *previous;
            dropTestedClocks(kept);
            if (kept.detection_ != detail::kNoClock || kept.response_ != detail::kNoClock) {
                contact.listensA_ = contact.listensA_ || kept.listensA_;
                contact.listensB_ = contact.listensB_ || kept.listensB_;
            }
            if (contact.detection_ == detail::kNoClock) {
                contact.detection_ = kept.detection_;
            }
            if (contact.response_ == detail::kNoClock) {
                contact.response_ = kept.response_;
            }
        }
        if (contact.detection_ != kDefaultCadenceClass || contact.response_ != detail::kNoClock) {
            m_nextStanding_.push_back(contact);
            m_standingFound_ = true;
        }
    }

    void keepUntestedContact(const detail::StandingContact &previous) {
        detail::StandingContact contact = previous;
        dropTestedClocks(contact);
        const bool clocked =
            contact.detection_ != detail::kNoClock || contact.response_ != detail::kNoClock;
        if (endpointChanged(previous) || !(contact.dormant_ || clocked)) {
            contact = previous;
            if (!rehome(contact)) {
                queueListeners(previous);
                return;
            }
            if (contact.dormant_ && !previous.dormant_) {
                queueListeners(previous);
            }
        }
        holdContact(contact);
    }

    // Carries the last update's contacts over this update's tests.
    void updateStandingContacts() {
        buffer_->heldPairsChanged_ = true;
        m_standingFound_ = false;
        collectPreviousPairs();
        const auto middle = static_cast<std::ptrdiff_t>(m_standing_.size());
        m_standing_.insert(m_standing_.end(), m_previousFound_.begin(), m_previousFound_.end());
        std::inplace_merge(
            m_standing_.begin(),
            m_standing_.begin() + middle,
            m_standing_.end(),
            detail::standingContactLess
        );
        m_nextStanding_.clear();
        m_nextStanding_.reserve(m_standing_.size() + m_found_.size());
        m_heldListeners_.clear();
        m_otherHeldListeners_.clear();
        buffer_->heldPairs_.clear();
        auto found = m_found_.begin();
        for (const detail::StandingContact &previous : m_standing_) {
            for (; found != m_found_.end() && detail::standingContactLess(*found, previous);
                 ++found) {
                keepFoundContact(*found, nullptr);
            }
            if (found != m_found_.end() && detail::sameContact(*found, previous)) {
                keepFoundContact(*found, &previous);
                ++found;
            } else {
                keepUntestedContact(previous);
            }
        }
        for (; found != m_found_.end(); ++found) {
            keepFoundContact(*found, nullptr);
        }
        m_standing_.swap(m_nextStanding_);
        std::sort(
            m_otherHeldListeners_.begin(),
            m_otherHeldListeners_.end(),
            detail::heldListenerLess
        );
        const auto heldMiddle = static_cast<std::ptrdiff_t>(m_heldListeners_.size());
        m_heldListeners_.insert(
            m_heldListeners_.end(),
            m_otherHeldListeners_.begin(),
            m_otherHeldListeners_.end()
        );
        std::inplace_merge(
            m_heldListeners_.begin(),
            m_heldListeners_.begin() + heldMiddle,
            m_heldListeners_.end(),
            detail::heldListenerLess
        );
        if constexpr (kCheckListenerRows) {
            IR_ASSERT(
                std::is_sorted(
                    m_heldListeners_.begin(),
                    m_heldListeners_.end(),
                    detail::heldListenerLess
                ),
                "Derived held listeners are not in listener order"
            );
        }
        m_standingDetection_ = 0u;
        m_standingResponse_ = 0u;
        for (const detail::StandingContact &contact : m_standing_) {
            if (contact.detection_ != detail::kNoClock) {
                m_standingDetection_ |= IRPrefab::ColliderIndex::classBit(contact.detection_);
            }
            if (contact.response_ != detail::kNoClock) {
                m_standingResponse_ |= IRPrefab::ColliderIndex::classBit(contact.response_);
            }
        }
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

    std::span<const detail::HeldListener> heldContactsOf(IREntity::EntityId listener) const {
        const auto first = std::lower_bound(
            m_heldListeners_.begin(),
            m_heldListeners_.end(),
            listener,
            [](const detail::HeldListener &held, IREntity::EntityId id) {
                return held.listener_ < id;
            }
        );
        auto last = first;
        while (last != m_heldListeners_.end() && last->listener_ == listener) {
            ++last;
        }
        return {first, last};
    }

    // The event of a listener no test of this update touched: a stay while a
    // contact of it is held, else no contact. A held contact on a clock keeps
    // the counterpart and normal its last test named; a listener left with
    // other contacts names the lowest of them, with no normal.
    void writeUntouched(IREntity::EntityId listener, C_ContactEvent &event) const {
        const std::span<const detail::HeldListener> held = heldContactsOf(listener);
        if (held.empty()) {
            writeEvent(event, nullptr);
            return;
        }
        const bool primaryStands =
            std::any_of(held.begin(), held.end(), [&event](const detail::HeldListener &contact) {
                return !contact.dormant_ && contact.other_ == event.otherEntity_;
            });
        if (!primaryStands) {
            event.otherEntity_ = held.front().other_;
            event.normal_ = vec3(0.0f);
        }
        event.wasTouching_ = event.touching_;
        event.touching_ = true;
        event.entered_ = false;
        event.stayed_ = true;
        event.exited_ = false;
        event.first_ = 0;
        event.count_ = 0;
        event.tick_ = buffer_->tick_;
        event.time_ = 0.0f;
    }

    void noteEdge(IREntity::EntityId listener, const C_ContactEvent &event) {
        if (event.entered_ || event.exited_) {
            m_edges_.push_back(listener);
        }
    }

    // Whether a later class dispatch of this update writes the listener's event.
    static bool writtenByRow(const detail::ColliderState &listener) {
        return listener.filed_ && listener.awake_ && listener.sampled_ &&
               listener.class_ != kDefaultCadenceClass &&
               cadenceClassDue(IRTime::Events::UPDATE, listener.class_);
    }

    bool touchedByTest(IREntity::EntityId listener) const {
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

    // Writes the event of a listener no test of this update touched, unless
    // this update wrote it already or a row tick will. Returns whether it wrote
    // a release. A listener of a class out of collision keeps its event, less
    // the edge flags.
    bool settleListener(IREntity::EntityId listener) {
        if (touchedByTest(listener)) {
            return false;
        }
        const auto event = IREntity::getComponentOptional<C_ContactEvent>(listener);
        if (!event || (*event)->tick_ == buffer_->tick_) {
            return false;
        }
        const detail::ColliderState state = colliderState(listener);
        if (writtenByRow(state)) {
            return false;
        }
        if (state.awake_ && holds(index_->disabledClasses_, state.class_)) {
            (*event)->entered_ = false;
            (*event)->exited_ = false;
            return false;
        }
        writeUntouched(listener, **event);
        noteEdge(listener, **event);
        return !(*event)->touching_;
    }

    // A listener that left class 0 carries the edge its last row tick wrote.
    void clearEdgesOfChangedRows() {
        for (const IREntity::EntityId changed : contactChanges_) {
            const auto event = IREntity::getComponentOptional<C_ContactEvent>(changed);
            if (event && ((*event)->entered_ || (*event)->exited_)) {
                rows_ += settleListener(changed) ? 1u : 0u;
            }
        }
    }

    // A listener built touching (`C_ContactEvent{true}`) or just declared
    // static holds an event no row tick writes; its filing settles it,
    // once every class has been tested against it.
    void settleFirstSeenListeners() {
        using IRPrefab::ColliderIndex::kListener;
        std::uint8_t untested = 0u;
        for (CadenceClassId cls = 1; cls < kCadenceClassCount; ++cls) {
            if (!holds(m_tested_, cls) && !index_->partitions_[cls - 1].movers_.empty()) {
                untested |= IRPrefab::ColliderIndex::classBit(cls);
            }
        }
        std::erase_if(m_firstSight_, [this](detail::FirstSightListener &waiting) {
            waiting.untested_ &= static_cast<std::uint8_t>(~m_tested_);
            if (waiting.untested_ != 0u) {
                return false;
            }
            rows_ += settleListener(waiting.listener_) ? 1u : 0u;
            return true;
        });
        for (const IREntity::EntityId filed : index_->filedListeners_) {
            if (untested != 0u) {
                m_firstSight_.push_back({filed, untested});
            } else {
                rows_ += settleListener(filed) ? 1u : 0u;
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
                    settleListener(index_->movers_[record].record_.id_);
                }
            }
        }
    }
};

} // namespace IRSystem

#endif /* SYSTEM_COLLISION_NOTE_PLATFORM_H */
