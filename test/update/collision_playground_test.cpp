#include <gtest/gtest.h>

#include <collision_overlap_demo/playground_hits.hpp>

#include <irreden/ir_entity.hpp>
#include <irreden/ir_job.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_time.hpp>
#include <irreden/job/job_manager.hpp>
#include <irreden/time/time_manager.hpp>

#include <irreden/entity/components/component_local_transform.hpp>
#include <irreden/update/components/component_acceleration_3d.hpp>
#include <irreden/update/components/component_body_contact_response.hpp>
#include <irreden/update/components/component_collider_iso3d_aabb.hpp>
#include <irreden/update/components/component_collision_layer.hpp>
#include <irreden/update/components/component_contact_event.hpp>

#include <memory>

namespace {

using namespace IRComponents;

struct World {
    explicit World(int workers, std::size_t bodies = 4, bool *relaunchRequested = nullptr) {
        if (workers > 0) {
            jobs_ = std::make_unique<IRJob::JobManager>(workers);
        }
        Playground::Simulation simulation = Playground::createSimulation(bodies, relaunchRequested);
        hits_ = simulation.hits_;
        systems_.registerPipeline(IRTime::Events::UPDATE, simulation.systems_);
    }

    void update() {
        systems_.executePipeline(IRTime::Events::UPDATE);
    }

    IRTime::TimeManager time_;
    IREntity::EntityManager entities_;
    IRSystem::SystemManager systems_;
    std::unique_ptr<IRJob::JobManager> jobs_;
    const Playground::HitTracker *hits_ = nullptr;
};

struct BodySpec {
    vec3 position_;
    vec3 velocity_ = vec3(0.0f);
    bool hasFloor_ = false;
    bool bodyContact_ = false;
};

IREntity::EntityId spawnBody(const BodySpec &spec) {
    C_CollisionResponse response{0.5f, 0.0f, true, 0.0f};
    response.hasFloor_ = spec.hasFloor_;
    const IREntity::EntityId body = IREntity::createEntity(
        C_LocalTransform{spec.position_},
        C_Velocity3D{spec.velocity_},
        C_Acceleration3D{0.0f, 0.0f, 0.0f},
        C_ColliderIso3DAABB{vec3(1.0f)},
        C_CollisionLayer{
            Playground::kBodyLayer,
            Playground::kBodyLayer | Playground::kArenaLayer,
            true
        },
        C_ContactEvent{},
        response,
        C_PlaygroundBody{}
    );
    if (spec.bodyContact_) {
        IREntity::setComponent(body, C_BodyContactResponse{});
    }
    return body;
}

int flashTicks(IREntity::EntityId body) {
    return IREntity::getComponent<C_PlaygroundBody>(body).flashTicks_;
}

const C_ContactEvent &contact(IREntity::EntityId body) {
    return IREntity::getComponent<C_ContactEvent>(body);
}

class CollisionPlaygroundTest : public ::testing::TestWithParam<int> {};

TEST_P(CollisionPlaygroundTest, ARequestedRelaunchReachesAllBodiesForOneUpdate) {
    bool relaunchRequested = false;
    World world{GetParam(), 2, &relaunchRequested};
    const auto first = spawnBody({.position_ = vec3(-15.0f, 0.0f, -10.0f)});
    const auto second = spawnBody({.position_ = vec3(15.0f, 0.0f, -10.0f)});
    IREntity::getComponent<C_PlaygroundBody>(second).ordinal_ = 1;

    world.update();
    EXPECT_EQ(IREntity::getComponent<C_PlaygroundBody>(first).relaunches_, 0);
    EXPECT_EQ(IREntity::getComponent<C_PlaygroundBody>(second).relaunches_, 0);

    relaunchRequested = true;
    world.update();
    EXPECT_EQ(
        IREntity::getComponent<C_Velocity3D>(first).velocity_,
        Playground::launchVelocity(0, 1)
    );
    EXPECT_EQ(
        IREntity::getComponent<C_Velocity3D>(second).velocity_,
        Playground::launchVelocity(1, 1)
    );
    EXPECT_FALSE(relaunchRequested);

    world.update();
    EXPECT_EQ(IREntity::getComponent<C_PlaygroundBody>(first).relaunches_, 1);
    EXPECT_EQ(IREntity::getComponent<C_PlaygroundBody>(second).relaunches_, 1);
    EXPECT_EQ(world.hits_->hits(), 0);
}

// A wall the body's box is flush with keeps its event touching without a
// response, so the visitor joins a contact set that is already open.
TEST_P(CollisionPlaygroundTest, ABodyJoiningAnOpenContactSetIsOneHitOnEach) {
    World world{GetParam()};
    IREntity::createEntity(
        C_LocalTransform{vec3(2.0f, 0.0f, 0.0f)},
        C_ColliderIso3DAABB{vec3(1.0f)},
        C_CollisionLayer{Playground::kArenaLayer, Playground::kBodyLayer, true}
    );
    const IREntity::EntityId held = spawnBody({.position_ = vec3(0.0f)});
    const IREntity::EntityId visitor =
        spawnBody({.position_ = vec3(-2.5f, 0.0f, 0.0f), .velocity_ = vec3(15.0f, 0.0f, 0.0f)});

    world.update();
    ASSERT_TRUE(contact(held).touching_);
    ASSERT_EQ(world.hits_->hits(), 0);

    int enteredAtPairStart = -1;
    for (int tick = 0; tick < 6; ++tick) {
        world.update();
        if (world.hits_->hits() > 0 && enteredAtPairStart < 0) {
            enteredAtPairStart = contact(held).entered_ ? 1 : 0;
            EXPECT_EQ(flashTicks(held), Playground::kFlashTicks);
            EXPECT_EQ(flashTicks(visitor), Playground::kFlashTicks);
        }
    }
    EXPECT_EQ(enteredAtPairStart, 0);
    EXPECT_EQ(world.hits_->hits(), 2);
    EXPECT_LT(flashTicks(held), Playground::kFlashTicks);
}

// The floor plane is no entity: it files no contact, so only the velocity the
// response changed reports the bounce.
TEST_P(CollisionPlaygroundTest, AFloorBounceIsOneHit) {
    World world{GetParam()};
    const IREntity::EntityId body = spawnBody(
        {.position_ = vec3(0.0f, 0.0f, -1.6f),
         .velocity_ = vec3(0.0f, 0.0f, 15.0f),
         .hasFloor_ = true}
    );
    for (int tick = 0; tick < 6; ++tick) {
        world.update();
        EXPECT_FALSE(contact(body).touching_);
    }
    EXPECT_EQ(world.hits_->hits(), 1);
    EXPECT_GT(flashTicks(body), 0);

    for (int tick = 0; tick < Playground::kFlashTicks; ++tick) {
        world.update();
    }
    EXPECT_EQ(world.hits_->hits(), 1);
    EXPECT_EQ(flashTicks(body), 0);
}

TEST_P(CollisionPlaygroundTest, ARestedBodyIsLaunchedInTheSameUpdate) {
    World world{GetParam()};
    const IREntity::EntityId body = spawnBody(
        {.position_ = vec3(0.0f, 0.0f, -1.01f),
         .velocity_ = vec3(0.0f, 0.0f, 1.0f),
         .hasFloor_ = true,
         .bodyContact_ = true}
    );
    world.update();
    EXPECT_EQ(IREntity::getComponent<C_PlaygroundBody>(body).relaunches_, 1);
    EXPECT_EQ(
        IREntity::getComponent<C_Velocity3D>(body).velocity_,
        Playground::launchVelocity(0, 1)
    );
    world.update();
    EXPECT_LT(IREntity::getComponent<C_LocalTransform>(body).translation_.z, -1.0f);
}

TEST_P(CollisionPlaygroundTest, ABodyRestingOnAnotherBodyIsLaunchedAgain) {
    World world{GetParam(), 2};
    const IREntity::EntityId support =
        spawnBody({.position_ = vec3(0.0f, 0.0f, -1.0f), .hasFloor_ = true, .bodyContact_ = true});
    IREntity::removeComponent<C_PlaygroundBody>(support);
    const IREntity::EntityId upper = spawnBody(
        {.position_ = vec3(0.0f, 0.0f, -3.01f),
         .velocity_ = vec3(0.0f, 0.0f, 1.0f),
         .bodyContact_ = true}
    );

    world.update();

    EXPECT_EQ(IREntity::getComponent<C_PlaygroundBody>(upper).relaunches_, 1);
    EXPECT_EQ(
        IREntity::getComponent<C_Velocity3D>(upper).velocity_,
        Playground::launchVelocity(0, 1)
    );
    EXPECT_LT(IREntity::getComponent<C_LocalTransform>(upper).translation_.z, -2.9f);
}

TEST_P(CollisionPlaygroundTest, OptedInBodiesHitFlashAndFinishApart) {
    World world{GetParam(), 2};
    const IREntity::EntityId left = spawnBody(
        {.position_ = vec3(-2.0f, 0.0f, 0.0f),
         .velocity_ = vec3(6.0f, 0.0f, 0.0f),
         .bodyContact_ = true}
    );
    const IREntity::EntityId right = spawnBody(
        {.position_ = vec3(2.0f, 0.0f, 0.0f),
         .velocity_ = vec3(-6.0f, 0.0f, 0.0f),
         .bodyContact_ = true}
    );

    for (int tick = 0; tick < 30 && world.hits_->bodyHits() == 0; ++tick) {
        world.update();
    }

    ASSERT_GT(world.hits_->bodyHits(), 0u);
    EXPECT_GT(flashTicks(left), 0);
    EXPECT_GT(flashTicks(right), 0);
    EXPECT_EQ(world.hits_->overlappingPairs(), 0u);
}

TEST_P(CollisionPlaygroundTest, BodiesWithoutTheOptInTagDoNotReportPhysicalHits) {
    World world{GetParam(), 2};
    spawnBody({.position_ = vec3(-2.0f, 0.0f, 0.0f), .velocity_ = vec3(6.0f, 0.0f, 0.0f)});
    spawnBody({.position_ = vec3(2.0f, 0.0f, 0.0f), .velocity_ = vec3(-6.0f, 0.0f, 0.0f)});

    for (int tick = 0; tick < 15; ++tick) {
        world.update();
    }

    EXPECT_EQ(world.hits_->bodyHits(), 0u);
    EXPECT_GT(world.hits_->overlappingPairs(), 0u);
}

INSTANTIATE_TEST_SUITE_P(Workers, CollisionPlaygroundTest, ::testing::Values(0, 2));

} // namespace
