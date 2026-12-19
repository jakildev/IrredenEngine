#include <gtest/gtest.h>

#include <collision_overlap_demo/scale_scene.hpp>

#include <irreden/ir_entity.hpp>
#include <irreden/ir_job.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_time.hpp>
#include <irreden/job/job_manager.hpp>
#include <irreden/time/time_manager.hpp>

#include <irreden/update/systems/system_build_collider_index.hpp>
#include <irreden/update/systems/system_collision_note_platform.hpp>
#include <irreden/update/systems/system_propagate_transform.hpp>
#include <irreden/update/systems/system_velocity.hpp>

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

} // namespace
