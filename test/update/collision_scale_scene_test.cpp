#include <gtest/gtest.h>

#include <collision_overlap_demo/scale_scene.hpp>

#include <irreden/ir_entity.hpp>
#include <irreden/ir_job.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_time.hpp>
#include <irreden/job/job_manager.hpp>
#include <irreden/time/time_manager.hpp>

#include <irreden/common/static_residents.hpp>
#include <irreden/update/systems/system_build_collider_index.hpp>
#include <irreden/update/systems/system_collision_note_platform.hpp>
#include <irreden/update/systems/system_propagate_transform.hpp>
#include <irreden/update/systems/system_velocity.hpp>
#include <irreden/world/systems/system_assign_cadence_class.hpp>
#include <irreden/world/systems/system_propagate_chunk_membership.hpp>

#include <cstdint>
#include <memory>

namespace {

struct Contacts {
    int touching_ = 0;
    std::uint64_t hash_ = 0;

    bool operator==(const Contacts &) const = default;
};

struct Run {
    ScaleStress::SceneSpec spec_;
    int ticks_ = 1;
    int workers_ = 0;
    // Entities created before the scene, which shift every collider's id.
    int entitiesBefore_ = 0;
};

// The contacts a cell of the collider scaling scene ends on.
Contacts contactsOf(const Run &run) {
    IRTime::TimeManager timeManager;
    IREntity::EntityManager entityManager;
    IRSystem::SystemManager systemManager;
    std::unique_ptr<IRJob::JobManager> jobs;
    if (run.workers_ > 0) {
        jobs = std::make_unique<IRJob::JobManager>(run.workers_);
    }
    systemManager.registerPipeline(
        IRTime::Events::UPDATE,
        {IRSystem::createSystem<IRSystem::VELOCITY_3D>(),
         IRSystem::createSystem<IRSystem::PROPAGATE_TRANSFORM>(),
         IRSystem::createSystem<IRSystem::BUILD_COLLIDER_INDEX>(),
         IRSystem::createSystem<IRSystem::COLLISION_NOTE_PLATFORM>()}
    );
    for (int i = 0; i < run.entitiesBefore_; ++i) {
        IREntity::createEntity(IRComponents::C_LocalTransform{});
    }
    const ScaleStress::Scene scene = ScaleStress::spawnScene(run.spec_);
    for (int tick = 0; tick < run.ticks_; ++tick) {
        systemManager.executePipeline(IRTime::Events::UPDATE);
    }
    ScaleStress::Fnv1a hash;
    const int touching = ScaleStress::hashContacts(scene, hash);
    return Contacts{touching, hash.value_};
}

constexpr ScaleStress::SceneSpec kThousandAllMoving{
    .mode_ = ScaleStress::Mode::EVENTS_ALL, .colliders_ = 1000, .movers_ = 1000
};
constexpr ScaleStress::SceneSpec kHundredThousandTenthMoving{
    .mode_ = ScaleStress::Mode::EVENTS_ALL,
    .colliders_ = 100000,
    .movers_ = 10000,
    .declareStatic_ = true
};

// The all-listening lines of docs/perf/collider-scaling/detection-lines.md,
// equal to the pair scan's.
constexpr Contacts kThousandAllMovingAtTick100{1000, 0x5edb0adee3d29af0ull};
constexpr Contacts kHundredThousandAtFirstUpdate{2000, 0x7cdd6dd502cc2b79ull};

TEST(CollisionScaleSceneTest, EveryColliderListeningAndMovingKeepsThePairScansContacts) {
    EXPECT_EQ(
        contactsOf({.spec_ = kThousandAllMoving, .ticks_ = 100}),
        kThousandAllMovingAtTick100
    );
    EXPECT_EQ(
        contactsOf({.spec_ = kThousandAllMoving, .ticks_ = 100, .workers_ = 2}),
        kThousandAllMovingAtTick100
    );
}

TEST(CollisionScaleSceneTest, EveryColliderListeningWithATenthMovingKeepsThePairScansContacts) {
    EXPECT_EQ(contactsOf({.spec_ = kHundredThousandTenthMoving}), kHundredThousandAtFirstUpdate);
}

TEST(CollisionScaleSceneTest, EntitiesCreatedBeforeTheSceneLeaveTheHashAlone) {
    EXPECT_EQ(
        contactsOf({.spec_ = kThousandAllMoving, .ticks_ = 100, .entitiesBefore_ = 37}),
        kThousandAllMovingAtTick100
    );
}

// What kMeasured updates of a cell did after its warm-up.
struct Work {
    std::uint64_t rows_ = 0;
    std::uint64_t pairs_ = 0;
    std::uint64_t buildRows_ = 0;
    std::uint64_t retagged_ = 0;
    int touching_ = 0;
};

constexpr int kWarmUp = 20;
constexpr int kMeasured = 40;

Work workOf(const ScaleStress::SceneSpec &spec, bool slowFirstChunkAfterWarmUp = false) {
    IRTime::TimeManager timeManager;
    IREntity::EntityManager entityManager;
    IRSystem::SystemManager systemManager;
    const IRSystem::SystemId build = IRSystem::createSystem<IRSystem::BUILD_COLLIDER_INDEX>();
    const IRSystem::SystemId detect = IRSystem::createSystem<IRSystem::COLLISION_NOTE_PLATFORM>();
    const IRSystem::SystemId assign = IRSystem::createSystem<IRSystem::ASSIGN_CADENCE_CLASS>();
    systemManager.registerPipeline(
        IRTime::Events::UPDATE,
        {IRSystem::createSystem<IRSystem::VELOCITY_3D>(),
         IRSystem::createSystem<IRSystem::PROPAGATE_TRANSFORM>(),
         build,
         detect,
         IRSystem::createSystem<IRSystem::PROPAGATE_CHUNK_MEMBERSHIP>(),
         assign}
    );
    // A static round ends with a RENDER pass; the warm-up settles the scene.
    systemManager.registerPipeline(
        IRTime::Events::RENDER,
        {IRSystem::createFrameSystem("ScaleSceneRender", []() {})}
    );
    const ScaleStress::Scene scene = ScaleStress::spawnScene(spec);
    for (int tick = 0; tick < kWarmUp; ++tick) {
        systemManager.executePipeline(IRTime::Events::UPDATE);
        systemManager.executePipeline(IRTime::Events::RENDER);
        IRPrefab::Static::drain();
    }
    EXPECT_EQ(IRPrefab::Static::stats().settling_, 0u);
    if (slowFirstChunkAfterWarmUp) {
        ScaleStress::slowFirstChunk();
    }
    using namespace IRSystem;
    Work work;
    for (int tick = 0; tick < kMeasured; ++tick) {
        systemManager.executePipeline(IRTime::Events::UPDATE);
        work.rows_ += getSystemParams<System<COLLISION_NOTE_PLATFORM>>(detect)->rows_;
        work.pairs_ += getSystemParams<System<COLLISION_NOTE_PLATFORM>>(detect)->pairs_;
        work.buildRows_ += getSystemParams<System<BUILD_COLLIDER_INDEX>>(build)->rows_;
        work.retagged_ += getSystemParams<System<ASSIGN_CADENCE_CLASS>>(assign)->retagged_;
    }
    ScaleStress::Fnv1a hash;
    work.touching_ = ScaleStress::hashContacts(scene, hash);
    return work;
}

TEST(CollisionScaleSceneTest, ACadenceFourSceneDoesAQuarterOfItsTwinsWork) {
    for (const bool declareStatic : {false, true}) {
        ScaleStress::SceneSpec spec{
            .mode_ = ScaleStress::Mode::EVENTS_MOVERS,
            .colliders_ = 2000,
            .movers_ = declareStatic ? 200 : 2000,
            .declareStatic_ = declareStatic
        };
        const Work twin = workOf(spec);
        spec.slowChunks_ = ScaleStress::SlowChunks::ALL;
        const Work slow = workOf(spec);
        EXPECT_EQ(twin.buildRows_, static_cast<std::uint64_t>(kMeasured * spec.movers_));
        EXPECT_EQ(slow.buildRows_ * 4, twin.buildRows_);
        EXPECT_EQ(slow.rows_ * 4, twin.rows_);
        EXPECT_GT(slow.pairs_, 0u);
        EXPECT_GT(slow.touching_, 0);
        EXPECT_EQ(slow.touching_, twin.touching_);
    }
}

TEST(CollisionScaleSceneTest, OneChunksClassChangeMovesOnlyItsMovers) {
    const ScaleStress::SceneSpec spec{
        .mode_ = ScaleStress::Mode::EVENTS_MOVERS,
        .colliders_ = 2000,
        .movers_ = 200,
        .declareStatic_ = true,
        .slowChunks_ = ScaleStress::SlowChunks::FIRST_LATER
    };
    EXPECT_EQ(workOf(spec).retagged_, 0u);
    EXPECT_EQ(workOf(spec, true).retagged_, 40u);
}

} // namespace
