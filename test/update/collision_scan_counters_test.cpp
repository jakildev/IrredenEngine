#include <gtest/gtest.h>

#include <irreden/ir_entity.hpp>
#include <irreden/ir_job.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_time.hpp>
#include <irreden/job/job_manager.hpp>
#include <irreden/time/time_manager.hpp>

#include <irreden/common/components/component_local_transform.hpp>
#include <irreden/common/components/component_world_transform.hpp>
#include <irreden/update/components/component_collider_iso3d_aabb.hpp>
#include <irreden/update/components/component_collision_layer.hpp>
#include <irreden/update/components/component_collision_response.hpp>
#include <irreden/update/components/component_contact_event.hpp>
#include <irreden/update/components/component_velocity_3d.hpp>
#include <irreden/update/systems/system_collision_note_platform.hpp>
#include <irreden/update/systems/system_collision_response.hpp>
#include <irreden/update/systems/system_propagate_transform.hpp>
#include <irreden/update/systems/system_velocity.hpp>

#include <cstdint>

// The `rows_` / `pairs_` counters of the two collision scans, against hand
// counts of one dispatch. `rows_` counts a row once per hook that touches it,
// and both counters reset every dispatch.

namespace {

using IRComponents::C_ColliderIso3DAABB;
using IRComponents::C_CollisionLayer;
using IRComponents::C_CollisionResponse;
using IRComponents::C_ContactEvent;
using IRComponents::C_LocalTransform;
using IRComponents::C_Velocity3D;
using IRMath::vec3;

constexpr std::uint32_t kLayer = IRComponents::COLLISION_LAYER_DEFAULT;

class CollisionEventCountersTest : public testing::Test {
  protected:
    CollisionEventCountersTest()
        : m_events{IRSystem::createSystem<IRSystem::COLLISION_NOTE_PLATFORM>()} {
        m_system_manager.registerPipeline(
            IRTime::Events::UPDATE,
            {IRSystem::createSystem<IRSystem::PROPAGATE_TRANSFORM>(), m_events}
        );
    }

    static void makeListener(vec3 position) {
        IREntity::createEntity(
            C_LocalTransform{position},
            C_ColliderIso3DAABB{vec3(0.55f)},
            C_CollisionLayer{kLayer, kLayer, true},
            C_ContactEvent{}
        );
    }

    const IRSystem::System<IRSystem::COLLISION_NOTE_PLATFORM> &counters() const {
        return *IRSystem::getSystemParams<IRSystem::System<IRSystem::COLLISION_NOTE_PLATFORM>>(
            m_events
        );
    }

    IRTime::TimeManager m_time_manager;
    IREntity::EntityManager m_entity_manager;
    IRSystem::SystemManager m_system_manager;
    IRSystem::SystemId m_events;
};

// Three listeners, two of them touching, and a non-listener collider beside
// them that the scan never sees. Rows: 3 near-side rows in tick, 2 events
// written and 3 previous translations refreshed in endTick. Pairs: L(L-1).
TEST_F(CollisionEventCountersTest, CountsEveryHookAndResetsEachDispatch) {
    makeListener(vec3(0.0f));
    makeListener(vec3(1.0f, 0.0f, 0.0f));
    makeListener(vec3(20.0f, 0.0f, 0.0f));
    IREntity::createEntity(
        C_LocalTransform{vec3(0.0f, 1.0f, 0.0f)},
        C_ColliderIso3DAABB{vec3(0.55f)},
        C_CollisionLayer{kLayer, kLayer, true}
    );

    for (int i = 0; i < 2; ++i) {
        m_system_manager.executePipeline(IRTime::Events::UPDATE);
        EXPECT_EQ(counters().rows_, 3u + 2u + 3u);
        EXPECT_EQ(counters().pairs_, 3u * 2u);
    }
}

TEST_F(CollisionEventCountersTest, NoContactCountsTheScanAndTheRefreshOnly) {
    makeListener(vec3(0.0f));
    makeListener(vec3(20.0f, 0.0f, 0.0f));

    m_system_manager.executePipeline(IRTime::Events::UPDATE);
    EXPECT_EQ(counters().rows_, 2u + 2u);
    EXPECT_EQ(counters().pairs_, 2u * 1u);
}

// Rows: each row the beginTick snapshot reads (every non-body collider,
// solid or not) plus each body. Pairs: each solid a solid body is tested
// against; a non-solid body tests none.
class CollisionResponseCountersTest : public testing::Test {
  protected:
    static constexpr int kSolids = 3;
    static constexpr int kNonSolids = 1;
    static constexpr int kSolidBodies = 1200;

    CollisionResponseCountersTest()
        : m_response{IRSystem::createSystem<IRSystem::COLLISION_RESPONSE>()} {
        m_system_manager.registerPipeline(
            IRTime::Events::UPDATE,
            {IRSystem::createSystem<IRSystem::VELOCITY_3D>(),
             IRSystem::createSystem<IRSystem::PROPAGATE_TRANSFORM>(),
             m_response}
        );
    }

    static void makeBody(vec3 position, bool solid) {
        IREntity::createEntity(
            C_LocalTransform{position},
            C_Velocity3D{vec3(0.0f)},
            C_ColliderIso3DAABB{vec3(0.5f)},
            C_CollisionLayer{kLayer, kLayer, solid},
            C_CollisionResponse{}
        );
    }

    void buildScene() {
        for (int i = 0; i < kSolids + kNonSolids; ++i) {
            IREntity::createEntity(
                C_LocalTransform{vec3(4.0f * static_cast<float>(i), -10.0f, 0.0f)},
                C_ColliderIso3DAABB{vec3(1.0f)},
                C_CollisionLayer{kLayer, 0u, i < kSolids}
            );
        }
        for (int i = 0; i < kSolidBodies; ++i) {
            makeBody(vec3(2.0f * static_cast<float>(i), 10.0f, 0.0f), true);
        }
        makeBody(vec3(0.0f, 20.0f, 0.0f), false);
    }

    void expectCountsForTwoDispatches() {
        const auto *response =
            IRSystem::getSystemParams<IRSystem::System<IRSystem::COLLISION_RESPONSE>>(m_response);
        for (int i = 0; i < 2; ++i) {
            m_system_manager.executePipeline(IRTime::Events::UPDATE);
            EXPECT_EQ(response->rows_, kSolids + kNonSolids + kSolidBodies + 1u);
            EXPECT_EQ(response->pairs_, static_cast<std::uint64_t>(kSolidBodies) * kSolids);
        }
    }

    IRTime::TimeManager m_time_manager;
    IREntity::EntityManager m_entity_manager;
    IRSystem::SystemManager m_system_manager;
    IRSystem::SystemId m_response;
};

TEST_F(CollisionResponseCountersTest, InlineSerialCountsEachBodyAndSnapshotRow) {
    buildScene();
    expectCountsForTwoDispatches();
}

// More bodies than one PARALLEL_FOR grain, so the tick spans executors and
// endTick's reduction over the per-worker slots carries the total.
TEST_F(CollisionResponseCountersTest, WorkerSlotsSumToTheSerialCounts) {
    IRJob::JobManager jobs(2);
    buildScene();
    expectCountsForTwoDispatches();
}

} // namespace
