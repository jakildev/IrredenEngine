#include "common/allocation_counter.hpp"

#include <gtest/gtest.h>

#include <irreden/ir_entity.hpp>
#include <irreden/ir_job.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_time.hpp>
#include <irreden/job/job_manager.hpp>
#include <irreden/time/time_manager.hpp>

#include <irreden/entity/components/component_local_transform.hpp>
#include <irreden/entity/components/component_world_transform.hpp>
#include <irreden/system/components/component_cadence_class.hpp>
#include <irreden/system/components/component_static.hpp>
#include <irreden/update/components/component_body_contact_response.hpp>
#include <irreden/update/components/component_collider_iso3d_aabb.hpp>
#include <irreden/update/components/component_collision_layer.hpp>
#include <irreden/update/components/component_collision_response.hpp>
#include <irreden/update/components/component_contact_buffer.hpp>
#include <irreden/update/components/component_contact_event.hpp>
#include <irreden/update/components/component_velocity_3d.hpp>
#include <irreden/update/systems/system_collision_note_platform.hpp>
#include <irreden/update/systems/system_collision_response.hpp>
#include <irreden/update/systems/system_propagate_transform.hpp>
#include <irreden/update/systems/system_velocity.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <list>
#include <memory>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

// The contact records COLLISION_RESPONSE delivers to listeners: what reaches
// C_ContactBuffer, and that no row allocates to put it there. +z is down.

namespace {

using IRComponents::C_BodyContactResponse;
using IRComponents::C_CadenceClass;
using IRComponents::C_ColliderIso3DAABB;
using IRComponents::C_CollisionLayer;
using IRComponents::C_CollisionResponse;
using IRComponents::C_ContactBuffer;
using IRComponents::C_ContactEvent;
using IRComponents::C_LocalTransform;
using IRComponents::C_Static;
using IRComponents::C_Velocity3D;
using IRComponents::C_WorldTransform;
using IRComponents::ContactRecord;
using IREntity::EntityId;
using IRMath::vec3;

using Response = IRSystem::System<IRSystem::COLLISION_RESPONSE>;

constexpr std::uint32_t kSupportLayer = IRComponents::COLLISION_LAYER_DEFAULT;
constexpr std::uint32_t kBodyLayer = IRComponents::COLLISION_LAYER_PARTICLE;
constexpr IRSystem::CadenceClassId kSlowClass = 1;
constexpr vec3 kDown{0.0f, 0.0f, 1.0f};

std::size_t deliveryRoom(const Response &response) {
    return response.rowContacts_.capacity();
}
std::size_t overflowSlots(const Response &response) {
    return response.undeliveredRows_.capacity();
}
std::size_t overflowedRows(Response &response) {
    return response.deliverContacts_ ? response.undeliveredRows_.size() : 0u;
}
void provisionDelivery(Response &response, std::size_t records) {
    response.rowContactRoom_ = records;
}

using Record = std::tuple<
    EntityId,
    EntityId,
    float,
    int,
    int,
    std::uint32_t,
    std::uint32_t,
    IRSystem::CadenceClassId>;

Record identity(const ContactRecord &record) {
    return {
        record.self_,
        record.other_,
        record.time_,
        record.axis_,
        record.sign_,
        record.selfLayer_,
        record.otherLayer_,
        record.clock_
    };
}

std::vector<Record> sorted(const std::vector<ContactRecord> &records) {
    std::vector<Record> result;
    for (const ContactRecord &record : records) {
        result.push_back(identity(record));
    }
    std::sort(result.begin(), result.end());
    return result;
}

// One class's dispatch in the last update.
struct ClassReading {
    std::size_t rows_ = 0;
    std::size_t workerRows_ = 0;
    std::size_t allocations_ = 0;
    std::size_t overflowed_ = 0;
    bool grew_ = false;
};

// Runs the real COLLISION_RESPONSE hooks inside a system that reads each row's
// allocations on the thread that ran it. Everything a row fills other than its
// contact records is given room before the rows run.
struct World {
    explicit World(int workers = 0, bool detection = false)
        : jobs_{workers == 0 ? nullptr : std::make_unique<IRJob::JobManager>(workers)}
        , readings_(static_cast<std::size_t>(workers) + 1u) {
        const IRSystem::SystemId response = IRSystem::createSystem<
            C_LocalTransform,
            C_WorldTransform,
            C_Velocity3D,
            C_ColliderIso3DAABB,
            C_CollisionLayer,
            C_CollisionResponse,
            IRSystem::ParallelSafe>(
            "MeasuredCollisionResponse",
            [this](
                EntityId entity,
                C_LocalTransform &local,
                C_WorldTransform &world,
                C_Velocity3D &velocity,
                C_ColliderIso3DAABB &collider,
                C_CollisionLayer &layer,
                C_CollisionResponse &settings
            ) { row(entity, local, world, velocity, collider, layer, settings); },
            [this]() { begin(); },
            [this]() { end(); },
            IRSystem::RelationParams<>{},
            nullptr,
            Response::kConcurrency,
            Response::kGrainSize
        );
        IRSystem::getSystemManager().setSystemCadenceClassed(response, true);
        IRSystem::getSystemManager().recordEngineSystemId(IRSystem::COLLISION_RESPONSE, response);
        std::list<IRSystem::SystemId> pipeline{
            IRSystem::createSystem<IRSystem::VELOCITY_3D>(),
            IRSystem::createSystem<IRSystem::PROPAGATE_TRANSFORM>()
        };
        if (detection) {
            pipeline.push_back(IRSystem::createSystem<IRSystem::COLLISION_NOTE_PLATFORM>());
        }
        pipeline.push_back(response);
        systems_.registerPipeline(IRTime::Events::UPDATE, std::move(pipeline));
        IREntity::singleton<C_ContactBuffer>();
    }

    void tick() {
        classes_ = {};
        systems_.executePipeline(IRTime::Events::UPDATE);
    }

    const ClassReading &reading(IRSystem::CadenceClassId cls = 0) const {
        return classes_[cls];
    }

    std::vector<Record> pending() const {
        return sorted(IREntity::singleton<C_ContactBuffer>().responsePending_);
    }

    void begin() {
        response_.beginTick();
        constexpr std::size_t kRoom = 4096;
        for (std::size_t slot = 0; slot < readings_.size(); ++slot) {
            response_.candidatesByWorker_[slot].reserve(kRoom);
            response_.hitsByWorker_[slot].reserve(kRoom);
            response_.solidsByWorker_[slot].reserve(kRoom);
            response_.contactsByWorker_[slot].reserve(kRoom);
            response_.sleepResultsByWorker_[slot].reserve(kRoom);
            response_.sleepSupportsByWorker_[slot].reserve(kRoom);
            response_.wakeIdsByWorker_[slot].reserve(kRoom);
            response_.bodyRowsByWorker_[slot].reserve(kRoom);
            response_.bodySolidContactsByWorker_[slot].reserve(kRoom);
            response_.bodyNeighborsByWorker_[slot].reserve(kRoom);
            readings_[slot] = Reading{};
        }
        workerStarted_ = false;
        room_ = deliveryRoom(response_);
        slots_ = overflowSlots(response_);
    }

    void
    row(EntityId entity,
        C_LocalTransform &local,
        C_WorldTransform &world,
        C_Velocity3D &velocity,
        const C_ColliderIso3DAABB &collider,
        const C_CollisionLayer &layer,
        C_CollisionResponse &settings) {
        const auto slot = static_cast<std::size_t>(IRJob::workerId());
        if (slot != 0u) {
            workerStarted_ = true;
        } else if (waitForWorker_) {
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
            while (!workerStarted_ && std::chrono::steady_clock::now() < deadline) {
                std::this_thread::yield();
            }
            workerStarted_ = true;
        }
        const IRTest::AllocationCounter counter;
        response_.tick(entity, local, world, velocity, collider, layer, settings);
        readings_[slot].allocations_ += counter.allocations();
        ++readings_[slot].rows_;
    }

    void end() {
        ClassReading &reading = classes_[response_.class_];
        for (std::size_t slot = 0; slot < readings_.size(); ++slot) {
            reading.rows_ += readings_[slot].rows_;
            reading.workerRows_ += slot == 0u ? 0u : readings_[slot].rows_;
            reading.allocations_ += readings_[slot].allocations_;
        }
        reading.overflowed_ = overflowedRows(response_);
        reading.grew_ = deliveryRoom(response_) != room_ || overflowSlots(response_) != slots_;
        response_.endTick();
    }

    struct alignas(64) Reading {
        std::size_t rows_ = 0;
        std::size_t allocations_ = 0;
    };

    IRTime::TimeManager time_;
    IREntity::EntityManager entities_;
    IRSystem::SystemManager systems_;
    std::unique_ptr<IRJob::JobManager> jobs_;
    Response response_;
    std::vector<Reading> readings_;
    std::array<ClassReading, IRSystem::kCadenceClassCount> classes_{};
    std::size_t room_ = 0;
    std::size_t slots_ = 0;
    // Holds the main thread's rows until a worker has one.
    bool waitForWorker_ = false;
    std::atomic<bool> workerStarted_{false};
};

EntityId makeSupport(vec3 position, vec3 halfExtents, bool listens = true) {
    const EntityId support = IREntity::createEntity(
        C_LocalTransform{position},
        C_ColliderIso3DAABB{halfExtents},
        C_CollisionLayer{kSupportLayer, 0u, true}
    );
    if (listens) {
        IREntity::setComponent(support, C_ContactEvent{});
    }
    return support;
}

// A unit body `gap` above a support whose top is at z 0.5, moving down onto it.
EntityId makeBody(float x, float y, bool listens = true, float gap = 0.01f) {
    const EntityId body = IREntity::createEntity(
        C_LocalTransform{vec3(x, y, -gap)},
        C_Velocity3D{kDown},
        C_ColliderIso3DAABB{vec3(0.5f)},
        C_CollisionLayer{kBodyLayer, kSupportLayer, true},
        C_CollisionResponse{0.0f, 0.0f, true}
    );
    if (listens) {
        IREntity::setComponent(body, C_ContactEvent{});
    }
    return body;
}

std::vector<EntityId> makeTiedSupports(float x, float y, int count) {
    std::vector<EntityId> supports;
    for (int i = 0; i < count; ++i) {
        supports.push_back(makeSupport(vec3(x, y, 1.0f), vec3(0.9f, 0.9f, 0.5f)));
    }
    return supports;
}

void push(const std::vector<EntityId> &bodies) {
    for (const EntityId body : bodies) {
        IREntity::getComponent<C_Velocity3D>(body).velocity_ = kDown;
    }
}

void expectContact(
    std::vector<Record> &records,
    EntityId body,
    EntityId support,
    IRSystem::CadenceClassId cls = 0,
    bool bodyListens = true,
    bool supportListens = true
) {
    if (bodyListens) {
        records.emplace_back(body, support, -1.0f, 2, -1, kBodyLayer, kSupportLayer, cls);
    }
    if (supportListens) {
        records.emplace_back(support, body, -1.0f, 2, 1, kSupportLayer, kBodyLayer, cls);
    }
}

std::vector<Record> inOrder(std::vector<Record> records) {
    std::sort(records.begin(), records.end());
    return records;
}

void expectNoDeliveryAllocations(const ClassReading &reading, std::size_t rows) {
    EXPECT_EQ(reading.rows_, rows);
    EXPECT_EQ(reading.allocations_, 0u);
    EXPECT_FALSE(reading.grew_);
}

// ---- Records and allocations -------------------------------------------------

TEST(CollisionResponseDeliveryTest, EightBodiesOnOneSupportDeliverWithoutAllocating) {
    World world;
    const EntityId support = makeSupport(vec3(0.0f, 0.0f, 1.0f), vec3(50.0f, 5.0f, 0.5f));
    std::vector<EntityId> bodies;
    std::vector<Record> expected;
    for (int i = 0; i < 8; ++i) {
        bodies.push_back(makeBody(2.0f * static_cast<float>(i), 0.0f));
        expectContact(expected, bodies.back(), support);
    }
    expected = inOrder(std::move(expected));

    world.tick();
    expectNoDeliveryAllocations(world.reading(), 8u);
    EXPECT_EQ(world.pending(), expected);

    // Sixteen times the demand of the first update.
    for (int i = 8; i < 128; ++i) {
        bodies.push_back(makeBody(-50.0f + 0.7f * static_cast<float>(i), 0.0f));
        expectContact(expected, bodies.back(), support);
    }
    push(bodies);
    world.tick();
    expectNoDeliveryAllocations(world.reading(), 128u);
    EXPECT_EQ(world.pending(), inOrder(std::move(expected)));
}

TEST(CollisionResponseDeliveryTest, OneBodyOnEightTiedSupportsDeliversWithoutAllocating) {
    World world;
    const std::vector<EntityId> supports = makeTiedSupports(0.0f, 0.0f, 8);
    const EntityId body = makeBody(0.0f, 0.0f);
    std::vector<Record> expected;
    for (const EntityId support : supports) {
        expectContact(expected, body, support);
    }

    world.tick();
    expectNoDeliveryAllocations(world.reading(), 1u);
    EXPECT_EQ(world.pending(), inOrder(expected));

    for (const EntityId support : makeTiedSupports(0.0f, 0.0f, 72)) {
        expectContact(expected, body, support);
    }
    push({body});
    world.tick();
    expectNoDeliveryAllocations(world.reading(), 1u);
    EXPECT_EQ(world.reading().overflowed_, 1u);
    EXPECT_EQ(world.pending(), inOrder(expected));

    // The next update has room for what overflowed.
    push({body});
    world.tick();
    expectNoDeliveryAllocations(world.reading(), 1u);
    EXPECT_EQ(world.reading().overflowed_, 0u);
    EXPECT_EQ(world.pending(), inOrder(expected));

    // At rest the body meets nothing, and nothing of the last batch is left.
    world.tick();
    expectNoDeliveryAllocations(world.reading(), 1u);
    EXPECT_TRUE(world.pending().empty());
}

TEST(CollisionResponseDeliveryTest, OnlyListeningSidesAreDeliveredWithAndWithoutRoom) {
    for (const int supportCount : {8, 80}) {
        for (const auto &[bodyListens, supportListens] :
             {std::pair{true, false}, std::pair{false, true}, std::pair{false, false}}) {
            World world;
            const EntityId body = makeBody(0.0f, 0.0f, bodyListens);
            std::vector<Record> expected;
            for (int i = 0; i < supportCount; ++i) {
                const EntityId support =
                    makeSupport(vec3(0.0f, 0.0f, 1.0f), vec3(0.9f, 0.9f, 0.5f), supportListens);
                expectContact(expected, body, support, 0, bodyListens, supportListens);
            }

            world.tick();
            expectNoDeliveryAllocations(world.reading(), 1u);
            EXPECT_EQ(world.pending(), inOrder(std::move(expected)));
            const bool listens = bodyListens || supportListens;
            EXPECT_EQ(world.reading().overflowed_, listens && supportCount == 80 ? 1u : 0u);
            EXPECT_EQ(deliveryRoom(world.response_) > 0u, listens);
        }
    }
}

TEST(CollisionResponseDeliveryTest, OverflowedContactsReachTheirListenersInTheNextUpdate) {
    World world(0, true);
    const std::vector<EntityId> supports = makeTiedSupports(0.0f, 0.0f, 80);
    const EntityId body = makeBody(0.0f, 0.0f);
    std::vector<Record> expected;
    for (const EntityId support : supports) {
        expectContact(expected, body, support);
    }

    world.tick();
    ASSERT_EQ(world.reading().overflowed_, 1u);
    world.tick();

    EXPECT_EQ(
        sorted(IREntity::singleton<C_ContactBuffer>().records_),
        inOrder(std::move(expected))
    );
    EXPECT_EQ(IREntity::getComponent<C_ContactEvent>(body).count_, 80u);
    EXPECT_EQ(IREntity::getComponent<C_ContactEvent>(supports.back()).otherEntity_, body);
    EXPECT_TRUE(world.pending().empty());
    world.tick();
    EXPECT_TRUE(IREntity::singleton<C_ContactBuffer>().records_.empty());
}

// ---- Cadence -------------------------------------------------------------------

TEST(CollisionResponseDeliveryTest, EachDueClassDeliversItsOwnContactsOverItsOwnInterval) {
    World world;
    IRSystem::setCadenceClass(kSlowClass, 2u);
    std::vector<Record> fastContacts;
    std::vector<Record> slowContacts;
    const std::vector<EntityId> fastSupports = makeTiedSupports(0.0f, 0.0f, 80);
    // More than the room the fast class's overflow leaves behind.
    const std::vector<EntityId> slowSupports = makeTiedSupports(10.0f, 0.0f, 200);
    const EntityId fast = makeBody(0.0f, 0.0f);
    // Crossed in two updates but not in one, so only a sweep over the class's
    // own interval starts outside the supports.
    const EntityId slow = makeBody(10.0f, 0.0f, true, 0.04f);
    IREntity::setComponent(slow, C_CadenceClass<kSlowClass>{});
    for (const EntityId support : fastSupports) {
        expectContact(fastContacts, fast, support);
    }
    for (const EntityId support : slowSupports) {
        expectContact(slowContacts, slow, support, kSlowClass);
    }
    std::vector<Record> both = fastContacts;
    both.insert(both.end(), slowContacts.begin(), slowContacts.end());

    bool met = false;
    for (int update = 0; update < 6 && !met; ++update) {
        push({fast});
        world.tick();
        expectNoDeliveryAllocations(world.reading(), 1u);
        EXPECT_EQ(world.reading().overflowed_, update == 0 ? 1u : 0u);
        if (world.reading(kSlowClass).rows_ > 0u) {
            expectNoDeliveryAllocations(world.reading(kSlowClass), 1u);
            met = IREntity::getComponent<C_CollisionResponse>(slow).resting_;
            EXPECT_EQ(world.reading(kSlowClass).overflowed_, met ? 1u : 0u);
        }
        EXPECT_EQ(world.pending(), inOrder(met ? both : fastContacts)) << update;
    }
    ASSERT_TRUE(met);

    push({fast});
    world.tick();
    ASSERT_EQ(world.reading(kSlowClass).rows_, 0u);
    EXPECT_EQ(world.pending(), inOrder(fastContacts));
}

// ---- Executors -----------------------------------------------------------------

struct Crowd {
    std::vector<Record> first_;
    std::vector<Record> second_;
    std::size_t overflowed_ = 0;
};

// Bodies on one support, bodies on tied supports the pool has no room for, and
// piles of two bodies that respond to each other.
Crowd runCrowd(int workers) {
    constexpr int kPlain = 1024;
    constexpr int kTied = 40;
    constexpr int kPiles = 8;
    World world(workers);
    world.waitForWorker_ = workers > 0;
    std::vector<EntityId> bodies;
    makeSupport(vec3(1024.0f, 0.0f, 1.0f), vec3(1100.0f, 2.0f, 0.5f));
    for (int i = 0; i < kPlain; ++i) {
        bodies.push_back(makeBody(2.0f * static_cast<float>(i), 0.0f));
    }
    for (int i = 0; i < kTied; ++i) {
        const float x = 4.0f * static_cast<float>(i);
        makeTiedSupports(x, 20.0f, 12);
        bodies.push_back(makeBody(x, 20.0f));
    }
    makeSupport(vec3(0.0f, 40.0f, 1.0f), vec3(100.0f, 2.0f, 0.5f));
    for (int i = 0; i < kPiles; ++i) {
        for (const float gap : {0.01f, 1.01f}) {
            const EntityId body = makeBody(4.0f * static_cast<float>(i), 40.0f, true, gap);
            IREntity::getComponent<C_CollisionLayer>(body).collidesWithMask_ =
                kSupportLayer | kBodyLayer;
            IREntity::setComponent(body, C_BodyContactResponse{});
            bodies.push_back(body);
        }
    }

    Crowd crowd;
    world.tick();
    expectNoDeliveryAllocations(world.reading(), bodies.size());
    EXPECT_EQ(world.reading().workerRows_ > 0u, workers > 0);
    crowd.overflowed_ = world.reading().overflowed_;
    crowd.first_ = world.pending();
    EXPECT_EQ(crowd.first_.size(), 2u * (kPlain + 12u * kTied + 2u * kPiles));

    push(bodies);
    world.tick();
    expectNoDeliveryAllocations(world.reading(), bodies.size());
    EXPECT_EQ(world.reading().overflowed_, 0u);
    crowd.second_ = world.pending();
    return crowd;
}

TEST(CollisionResponseDeliveryTest, WorkersDeliverWhatTheMainThreadDelivers) {
    const Crowd inlined = runCrowd(0);
    const Crowd parallel = runCrowd(3);
    EXPECT_GT(inlined.overflowed_, 0u);
    EXPECT_GT(parallel.overflowed_, 0u);
    EXPECT_EQ(inlined.first_, parallel.first_);
    EXPECT_EQ(inlined.second_, parallel.second_);
    EXPECT_EQ(inlined.first_, inlined.second_);
}

TEST(CollisionResponseDeliveryTest, OneExecutorTakingEveryRowHasRoomForThem) {
    World world(3);
    makeSupport(vec3(256.0f, 0.0f, 1.0f), vec3(300.0f, 2.0f, 0.5f));
    constexpr int kBodies = Response::kGrainSize;
    for (int i = 0; i < kBodies; ++i) {
        makeBody(2.0f * static_cast<float>(i), 0.0f);
    }

    world.tick();

    // A node of one grain is not split, so it all runs on the main thread.
    EXPECT_EQ(world.reading().workerRows_, 0u);
    expectNoDeliveryAllocations(world.reading(), static_cast<std::size_t>(kBodies));
    EXPECT_EQ(world.reading().overflowed_, 0u);
    EXPECT_EQ(world.pending().size(), 2u * static_cast<std::size_t>(kBodies));
}

// ---- Overflow ------------------------------------------------------------------

TEST(CollisionResponseDeliveryTest, AnOverflowChangesNothingButWhereItsRecordsWait) {
    struct Outcome {
        std::vector<Record> pending_;
        std::uint64_t rows_ = 0;
        std::uint64_t pairs_ = 0;
        std::uint64_t queried_ = 0;
        std::size_t sleepResults_ = 0;
        vec3 position_{0.0f};
        vec3 velocity_{0.0f};
        bool resting_ = false;
    };
    const auto run = [](std::size_t room, std::size_t overflowed) {
        World world;
        // Only a contact with a resting solid leaves a sleep result.
        for (const EntityId support : makeTiedSupports(0.0f, 0.0f, 80)) {
            IREntity::setComponent(support, C_Static{});
        }
        // Integrated clear through the supports, so only a query over the whole
        // sweep finds them.
        const EntityId body = makeBody(0.0f, 0.0f);
        IREntity::getComponent<C_Velocity3D>(body).velocity_ = vec3(0.0f, 0.0f, 600.0f);
        IREntity::getComponent<C_CollisionResponse>(body).restSpeed_ = 1000.0f;
        provisionDelivery(world.response_, room);
        world.tick();
        EXPECT_EQ(world.reading().overflowed_, overflowed);
        return Outcome{
            world.pending(),
            world.response_.rows_,
            world.response_.pairs_,
            world.response_.queriedCandidates_,
            world.response_.sleepResultsByWorker_[0].size(),
            IREntity::getComponent<C_WorldTransform>(body).translation_,
            IREntity::getComponent<C_Velocity3D>(body).velocity_,
            IREntity::getComponent<C_CollisionResponse>(body).resting_
        };
    };

    const Outcome roomy = run(1024u, 0u);
    const Outcome overflowed = run(0u, 1u);

    EXPECT_EQ(roomy.pending_.size(), 160u);
    EXPECT_EQ(roomy.pending_, overflowed.pending_);
    EXPECT_EQ(roomy.rows_, overflowed.rows_);
    EXPECT_EQ(roomy.pairs_, overflowed.pairs_);
    EXPECT_EQ(roomy.queried_, overflowed.queried_);
    EXPECT_EQ(roomy.sleepResults_, 1u);
    EXPECT_EQ(overflowed.sleepResults_, 1u);
    EXPECT_EQ(roomy.position_, overflowed.position_);
    EXPECT_EQ(roomy.velocity_, overflowed.velocity_);
    EXPECT_TRUE(roomy.resting_);
    EXPECT_TRUE(overflowed.resting_);
}

TEST(CollisionResponseDeliveryTest, DistantSolidsTakeNoDeliveryRoom) {
    const auto run = [](int distantSolids) {
        World world;
        makeSupport(vec3(0.0f, 0.0f, 1.0f), vec3(50.0f, 5.0f, 0.5f));
        for (int i = 0; i < 8; ++i) {
            makeBody(2.0f * static_cast<float>(i), 0.0f);
        }
        for (int i = 0; i < distantSolids; ++i) {
            makeSupport(vec3(4.0f * static_cast<float>(i), 500.0f, 1.0f), vec3(0.5f));
        }
        world.tick();
        EXPECT_EQ(world.pending().size(), 16u);
        return std::pair{deliveryRoom(world.response_), overflowSlots(world.response_)};
    };
    const auto few = run(20);
    EXPECT_GT(few.first, 0u);
    EXPECT_EQ(few, run(200));
}

} // namespace
