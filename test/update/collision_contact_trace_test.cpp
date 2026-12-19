#include <gtest/gtest.h>

#include <irreden/ir_entity.hpp>
#include <irreden/ir_job.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_time.hpp>
#include <irreden/job/job_manager.hpp>
#include <irreden/math/physics.hpp>
#include <irreden/script/lua_script.hpp>
#include <irreden/time/time_manager.hpp>

#include <irreden/entity/components/component_local_transform.hpp>
#include <irreden/entity/components/component_world_transform.hpp>
#include <irreden/system/components/component_static.hpp>
#include <irreden/update/components/component_acceleration_3d.hpp>
#include <irreden/update/components/component_collider_index.hpp>
#include <irreden/update/components/component_collider_iso3d_aabb.hpp>
#include <irreden/update/components/component_collider_mover.hpp>
#include <irreden/update/components/component_collision_layer.hpp>
#include <irreden/update/components/component_contact_buffer.hpp>
#include <irreden/update/components/component_contact_event.hpp>
#include <irreden/update/components/component_contact_event_lua.hpp>
#include <irreden/update/components/component_rhythmic_launch.hpp>
#include <irreden/update/components/component_velocity_3d.hpp>
#include <irreden/update/systems/system_build_collider_index.hpp>
#include <irreden/update/systems/system_collision_event_clear.hpp>
#include <irreden/update/systems/system_collision_note_platform.hpp>
#include <irreden/update/systems/system_dispatch_lua_overlap.hpp>
#include <irreden/update/systems/system_propagate_transform.hpp>
#include <irreden/update/systems/system_rhythmic_launch.hpp>
#include <irreden/update/systems/system_velocity.hpp>

#include <sol/sol.hpp>

#include <cstdint>
#include <memory>
#include <set>
#include <stdexcept>
#include <tuple>
#include <utility>
#include <vector>

namespace {

using IRComponents::C_ColliderIndex;
using IRComponents::C_ColliderIso3DAABB;
using IRComponents::C_ColliderMover;
using IRComponents::C_CollisionLayer;
using IRComponents::C_ContactBuffer;
using IRComponents::C_ContactEvent;
using IRComponents::C_LocalTransform;
using IRComponents::C_RhythmicLaunch;
using IRComponents::C_Static;
using IRComponents::C_Velocity3D;
using IRComponents::C_WorldTransform;
using IREntity::EntityId;
using IRMath::vec3;
using IRMath::vec4;

using Pair = std::pair<EntityId, EntityId>;
using PairSet = std::set<Pair>;

constexpr std::uint32_t kListenerLayer = 1u << 8u;
constexpr std::uint32_t kOtherLayer = 1u << 9u;

class CollisionContactTraceTest : public testing::Test {
  protected:
    CollisionContactTraceTest()
        : m_timeManager{}
        , m_entityManager{}
        , m_systemManager{}
        , m_dispatch{IRSystem::createSystem<IRSystem::DISPATCH_LUA_OVERLAP>()} {
        m_systemManager.registerPipeline(
            IRTime::Events::UPDATE,
            {IRSystem::createSystem<IRSystem::VELOCITY_3D>(),
             IRSystem::createSystem<IRSystem::PROPAGATE_TRANSFORM>(),
             IRSystem::createSystem<IRSystem::COLLISION_EVENT_CLEAR>(),
             IRSystem::createSystem<IRSystem::COLLISION_NOTE_PLATFORM>(),
             m_dispatch}
        );
    }

    EntityId makeCollider(vec3 position, bool moving, vec3 velocity = vec3(0.0f)) {
        EntityId entity;
        if (moving) {
            entity = IREntity::createEntity(
                C_LocalTransform{position},
                C_ColliderIso3DAABB{vec3(0.55f)},
                C_CollisionLayer{kListenerLayer, kListenerLayer, true},
                C_ContactEvent{},
                C_Velocity3D{velocity}
            );
        } else {
            entity = IREntity::createEntity(
                C_LocalTransform{position},
                C_ColliderIso3DAABB{vec3(0.55f)},
                C_CollisionLayer{kListenerLayer, kListenerLayer, true},
                C_ContactEvent{}
            );
        }
        m_entities.push_back(entity);
        m_moving.push_back(moving);
        m_previousTranslation.push_back(vec3(0.0f));
        m_seen.push_back(false);
        m_wasTouching.push_back(false);
        return entity;
    }

    void tick() {
        m_systemManager.executePipeline(IRTime::Events::UPDATE);
    }

    void runSeededLattice();

    PairSet referencePairs() const {
        PairSet pairs;
        for (std::size_t i = 0; i < m_entities.size(); ++i) {
            const EntityId a = m_entities[i];
            const auto &transformA = IREntity::getComponent<C_WorldTransform>(a);
            const auto &colliderA = IREntity::getComponent<C_ColliderIso3DAABB>(a);
            const vec3 displacementA = m_moving[i] && m_seen[i]
                                           ? transformA.translation_ - m_previousTranslation[i]
                                           : vec3(0.0f);
            for (std::size_t j = i + 1; j < m_entities.size(); ++j) {
                const EntityId b = m_entities[j];
                const auto &transformB = IREntity::getComponent<C_WorldTransform>(b);
                const auto &colliderB = IREntity::getComponent<C_ColliderIso3DAABB>(b);
                const vec3 displacementB = m_moving[j] && m_seen[j]
                                               ? transformB.translation_ - m_previousTranslation[j]
                                               : vec3(0.0f);
                const vec3 centerA = transformA.translation_ + colliderA.centerOffset_;
                const vec3 centerB = transformB.translation_ + colliderB.centerOffset_;
                if (IRMath::sweptAabbOverlap(
                        centerA - colliderA.halfExtents_,
                        centerA + colliderA.halfExtents_,
                        centerB - colliderB.halfExtents_,
                        centerB + colliderB.halfExtents_,
                        displacementA - displacementB
                    )) {
                    pairs.emplace(a, b);
                }
            }
        }
        return pairs;
    }

    PairSet observedPairs() const {
        const auto *dispatch =
            IRSystem::getSystemParams<IRSystem::System<IRSystem::DISPATCH_LUA_OVERLAP>>(m_dispatch);
        PairSet pairs;
        for (const auto &pair : dispatch->previousPairs_) {
            pairs.emplace(pair.a_, pair.b_);
        }
        return pairs;
    }

    void rememberTick(const std::vector<bool> &touching) {
        for (std::size_t i = 0; i < m_entities.size(); ++i) {
            m_previousTranslation[i] =
                IREntity::getComponent<C_WorldTransform>(m_entities[i]).translation_;
            m_seen[i] = true;
            m_wasTouching[i] = touching[i];
        }
    }

    IRTime::TimeManager m_timeManager;
    IREntity::EntityManager m_entityManager;
    IRSystem::SystemManager m_systemManager;
    IRSystem::SystemId m_dispatch;
    std::vector<EntityId> m_entities;
    std::vector<bool> m_moving;
    std::vector<vec3> m_previousTranslation;
    std::vector<bool> m_seen;
    std::vector<bool> m_wasTouching;
};

void CollisionContactTraceTest::runSeededLattice() {
    std::uint32_t seed = 0x5684u;
    const auto nextSeed = [&seed]() {
        seed = seed * 1664525u + 1013904223u;
        return seed;
    };
    for (int y = 0; y < 8; ++y) {
        for (int x = 0; x < 8; ++x) {
            const std::uint32_t random = nextSeed();
            const float jitterX = static_cast<float>(random & 0xffu) / 1275.0f - 0.1f;
            const float jitterY = static_cast<float>((random >> 8u) & 0xffu) / 1275.0f - 0.1f;
            const bool moving = ((x + y * 8) & 1) == 0;
            const float direction = (random & (1u << 16u)) == 0u ? -1.0f : 1.0f;
            makeCollider(
                vec3(
                    static_cast<float>(x) * 1.3f + jitterX,
                    static_cast<float>(y) * 1.3f + jitterY,
                    0.0f
                ),
                moving,
                vec3(direction * 2.4f, 0.0f, 0.0f)
            );
        }
    }

    int enters = 0;
    int stays = 0;
    int exits = 0;
    for (int tickIndex = 0; tickIndex < 120; ++tickIndex) {
        tick();
        const PairSet expectedPairs = referencePairs();
        EXPECT_EQ(observedPairs(), expectedPairs) << "pair set on tick " << tickIndex;

        std::vector<bool> touching(m_entities.size(), false);
        for (const Pair &pair : expectedPairs) {
            for (std::size_t i = 0; i < m_entities.size(); ++i) {
                if (m_entities[i] == pair.first || m_entities[i] == pair.second) {
                    touching[i] = true;
                }
            }
        }
        for (std::size_t i = 0; i < m_entities.size(); ++i) {
            const auto &event = IREntity::getComponent<C_ContactEvent>(m_entities[i]);
            EXPECT_EQ(event.touching_, touching[i]) << "listener " << i << " tick " << tickIndex;
            EXPECT_EQ(event.entered_, touching[i] && !m_wasTouching[i])
                << "listener " << i << " tick " << tickIndex;
            EXPECT_EQ(event.stayed_, touching[i] && m_wasTouching[i])
                << "listener " << i << " tick " << tickIndex;
            EXPECT_EQ(event.exited_, !touching[i] && m_wasTouching[i])
                << "listener " << i << " tick " << tickIndex;
            enters += touching[i] && !m_wasTouching[i] ? 1 : 0;
            stays += touching[i] && m_wasTouching[i] ? 1 : 0;
            exits += !touching[i] && m_wasTouching[i] ? 1 : 0;
        }
        rememberTick(touching);
    }

    EXPECT_GT(enters, 0);
    EXPECT_GT(stays, 0);
    EXPECT_GT(exits, 0);
}

TEST_F(CollisionContactTraceTest, SeededLatticeMatchesPairReferenceFor120Ticks) {
    runSeededLattice();
}

TEST_F(CollisionContactTraceTest, SeededLatticeMatchesPairReferenceWithTwoWorkers) {
    IRJob::JobManager jobs(2);
    IRJob::ParallelTuning &tuning =
        IRSystem::getSystemParams<IRSystem::System<IRSystem::COLLISION_NOTE_PLATFORM>>(
            IRSystem::findSystem(IRSystem::COLLISION_NOTE_PLATFORM)
        )
            ->queryTuning_;
    tuning.minItemsToParallelize_ = 1;
    tuning.minChunk_ = 4;
    runSeededLattice();
}

TEST_F(CollisionContactTraceTest, TwoOverlapsChooseTheLowerOtherIdWhenTimesTie) {
    const EntityId listener = makeCollider(vec3(0.0f), false);
    const EntityId lowerCollider = makeCollider(vec3(-0.25f, 0.0f, 0.0f), false);
    makeCollider(vec3(0.25f, 0.0f, 0.0f), false);

    tick();

    const auto &event = IREntity::getComponent<C_ContactEvent>(listener);
    ASSERT_TRUE(event.entered_);
    EXPECT_EQ(event.otherEntity_, lowerCollider);
    EXPECT_FLOAT_EQ(event.time_, -1.0f);
    EXPECT_EQ(event.count_, 2u);
}

class CollisionContactBufferTest : public testing::Test {
  protected:
    CollisionContactBufferTest()
        : m_entityManager{}
        , m_systemManager{} {
        m_systemManager.registerPipeline(
            IRTime::Events::UPDATE,
            {IRSystem::createSystem<IRSystem::COLLISION_EVENT_CLEAR>(),
             IRSystem::createSystem<IRSystem::COLLISION_NOTE_PLATFORM>()}
        );
    }

    // A collider the index last saw at `previous`, before its first build.
    EntityId makeCollider(vec3 current, vec3 previous, bool moving) {
        const C_ColliderMover seen{previous, 0u, C_ColliderIndex::kNeverBuilt};
        if (moving) {
            return IREntity::createEntity(
                C_WorldTransform{current, vec4(0.0f, 0.0f, 0.0f, 1.0f), vec3(1.0f)},
                C_ColliderIso3DAABB{vec3(0.55f)},
                C_CollisionLayer{kListenerLayer, kListenerLayer, true},
                C_ContactEvent{},
                seen,
                C_Velocity3D{vec3(0.0f)}
            );
        }
        return IREntity::createEntity(
            C_WorldTransform{current, vec4(0.0f, 0.0f, 0.0f, 1.0f), vec3(1.0f)},
            C_ColliderIso3DAABB{vec3(0.55f)},
            C_CollisionLayer{kListenerLayer, kListenerLayer, true},
            C_ContactEvent{},
            seen
        );
    }

    void tick() {
        m_systemManager.executePipeline(IRTime::Events::UPDATE);
    }

    IREntity::EntityManager m_entityManager;
    IRSystem::SystemManager m_systemManager;
};

TEST_F(CollisionContactBufferTest, ContactsSortByTimeBeforeOtherId) {
    const EntityId listener = makeCollider(vec3(0.0f), vec3(0.0f), false);
    const EntityId laterLowerId = makeCollider(vec3(0.0f), vec3(-3.0f, 0.0f, 0.0f), true);
    const EntityId earlierHigherId = makeCollider(vec3(0.0f), vec3(-2.0f, 0.0f, 0.0f), true);

    tick();

    const C_ContactEvent &event = IREntity::getComponent<C_ContactEvent>(listener);
    ASSERT_EQ(event.count_, 2u);
    EXPECT_EQ(event.otherEntity_, earlierHigherId);
    EXPECT_NE(event.otherEntity_, laterLowerId);
    const C_ContactBuffer &buffer = IREntity::singleton<C_ContactBuffer>();
    EXPECT_EQ(buffer.records_[event.first_].other_, earlierHigherId);
    EXPECT_LT(buffer.records_[event.first_].time_, buffer.records_[event.first_ + 1].time_);
    EXPECT_FLOAT_EQ(event.time_, buffer.records_[event.first_].time_);
}

TEST_F(CollisionContactBufferTest, PrimaryNormalNamesTheTouchedFace) {
    const EntityId falling = makeCollider(vec3(0.0f), vec3(0.0f, 0.0f, 3.0f), true);
    makeCollider(vec3(0.0f), vec3(0.0f), false);
    const EntityId alreadyOverlapping =
        makeCollider(vec3(10.0f, 0.0f, 0.0f), vec3(10.0f, 0.0f, 0.0f), false);
    makeCollider(vec3(10.0f, 0.0f, 0.0f), vec3(10.0f, 0.0f, 0.0f), false);

    tick();

    const C_ContactEvent &landing = IREntity::getComponent<C_ContactEvent>(falling);
    EXPECT_EQ(landing.normal_, vec3(0.0f, 0.0f, -1.0f));
    const C_ContactEvent &overlap = IREntity::getComponent<C_ContactEvent>(alreadyOverlapping);
    EXPECT_EQ(overlap.normal_, vec3(0.0f));
}

class LuaCollisionContactTraceTest : public testing::Test {
  protected:
    LuaCollisionContactTraceTest()
        : m_lua{}
        , m_entityManager{}
        , m_systemManager{} {
        m_lua.bindLuaDrivenEcs();
        m_lua.registerPrefabSystems<
            IRSystem::COLLISION_EVENT_CLEAR,
            IRSystem::COLLISION_NOTE_PLATFORM,
            IRSystem::DISPATCH_LUA_OVERLAP>();
        m_systemManager.registerPipeline(
            IRTime::Events::UPDATE,
            {IRSystem::findSystem(IRSystem::COLLISION_EVENT_CLEAR),
             IRSystem::findSystem(IRSystem::COLLISION_NOTE_PLATFORM),
             IRSystem::findSystem(IRSystem::DISPATCH_LUA_OVERLAP)}
        );
    }

    EntityId makeCollider(vec3 position, std::uint32_t layer, std::uint32_t mask) {
        return IREntity::createEntity(
            C_WorldTransform{position, vec4(0.0f, 0.0f, 0.0f, 1.0f), vec3(1.0f)},
            C_ColliderIso3DAABB{vec3(0.6f)},
            C_CollisionLayer{layer, mask, true},
            C_ContactEvent{}
        );
    }

    void tick() {
        m_systemManager.executePipeline(IRTime::Events::UPDATE);
    }

    IRScript::LuaScript m_lua;
    IREntity::EntityManager m_entityManager;
    IRSystem::SystemManager m_systemManager;
};

TEST_F(LuaCollisionContactTraceTest, ThreeSimultaneousLuaEntersAreInPairOrder) {
    auto result = m_lua.lua().safe_script(R"lua(
        enters = {}
        IRCollision.onOverlapEnter(256, 512, function(listener, other)
            table.insert(enters, other)
        end)
    )lua");
    ASSERT_TRUE(result.valid());

    makeCollider(vec3(0.0f), kListenerLayer, kOtherLayer);
    const EntityId left = makeCollider(vec3(-0.9f, 0.0f, 0.0f), kOtherLayer, kListenerLayer);
    const EntityId middle = makeCollider(vec3(0.0f), kOtherLayer, kListenerLayer);
    const EntityId right = makeCollider(vec3(0.9f, 0.0f, 0.0f), kOtherLayer, kListenerLayer);

    tick();

    const sol::table enters = m_lua.lua()["enters"];
    ASSERT_EQ(enters.size(), 3u);
    EXPECT_EQ(enters[1].get<EntityId>(), left);
    EXPECT_EQ(enters[2].get<EntityId>(), middle);
    EXPECT_EQ(enters[3].get<EntityId>(), right);
}

TEST_F(LuaCollisionContactTraceTest, EveryEnterPrecedesEveryExitInOneTick) {
    auto result = m_lua.lua().safe_script(R"lua(
        callbacks = {}
        IRCollision.onOverlapEnter(256, 512, function(listener, other)
            table.insert(callbacks, "enter")
        end)
        IRCollision.onOverlapExit(256, 512, function(listener, other)
            table.insert(callbacks, "exit")
        end)
    )lua");
    ASSERT_TRUE(result.valid());

    makeCollider(vec3(0.0f), kListenerLayer, kOtherLayer);
    const EntityId oldOther = makeCollider(vec3(0.0f), kOtherLayer, kListenerLayer);
    tick();
    m_lua.lua().script("callbacks = {}");
    IREntity::getComponent<C_WorldTransform>(oldOther).translation_ = vec3(20.0f, 0.0f, 0.0f);
    makeCollider(vec3(0.0f), kOtherLayer, kListenerLayer);
    tick();

    const sol::table callbacks = m_lua.lua()["callbacks"];
    ASSERT_EQ(callbacks.size(), 2u);
    EXPECT_EQ(callbacks[1].get<std::string>(), "enter");
    EXPECT_EQ(callbacks[2].get<std::string>(), "exit");
}

TEST_F(LuaCollisionContactTraceTest, ContactsReturnsBothListenerRecords) {
    IRScript::bindLuaType<C_ContactEvent>(m_lua);
    const EntityId listener = makeCollider(vec3(0.0f), kListenerLayer, kOtherLayer);
    const EntityId lowerOther = makeCollider(vec3(-0.25f, 0.0f, 0.0f), kOtherLayer, kListenerLayer);
    const EntityId higherOther = makeCollider(vec3(0.25f, 0.0f, 0.0f), kOtherLayer, kListenerLayer);
    tick();

    m_lua.lua()["event"] = IREntity::getComponent<C_ContactEvent>(listener);
    auto result = m_lua.lua().safe_script(R"lua(
        return event.count, event.first, event.other, event.time,
            event.entered, event.touching, IRCollision.contacts(event)
    )lua");
    ASSERT_TRUE(result.valid());
    const auto values =
        result.get<std::tuple<std::size_t, std::size_t, EntityId, float, bool, bool, sol::table>>();
    EXPECT_EQ(std::get<0>(values), 2u);
    EXPECT_EQ(std::get<1>(values), IREntity::getComponent<C_ContactEvent>(listener).first_);
    EXPECT_EQ(std::get<2>(values), lowerOther);
    EXPECT_FLOAT_EQ(std::get<3>(values), -1.0f);
    EXPECT_TRUE(std::get<4>(values));
    EXPECT_TRUE(std::get<5>(values));
    const sol::table contacts = std::get<6>(values);
    ASSERT_EQ(contacts.size(), 2u);
    EXPECT_EQ(contacts[1].get<sol::table>()["other"].get<EntityId>(), lowerOther);
    EXPECT_EQ(contacts[2].get<sol::table>()["other"].get<EntityId>(), higherOther);

    const auto writeResult = m_lua.lua().safe_script("event.count = 0", sol::script_pass_on_error);
    EXPECT_FALSE(writeResult.valid());
}

TEST_F(LuaCollisionContactTraceTest, DestroyedColliderIdReachesExitHandler) {
    auto result = m_lua.lua().safe_script(R"lua(
        exitedListener = 0
        exitedOther = 0
        IRCollision.onOverlapExit(256, 512, function(listener, other)
            exitedListener = listener
            exitedOther = other
        end)
    )lua");
    ASSERT_TRUE(result.valid());

    const EntityId listener = makeCollider(vec3(0.0f), kListenerLayer, kOtherLayer);
    const EntityId destroyed = makeCollider(vec3(0.0f), kOtherLayer, kListenerLayer);
    tick();
    m_entityManager.destroyEntity(destroyed);
    tick();

    EXPECT_EQ(m_lua.lua()["exitedListener"].get<EntityId>(), listener);
    EXPECT_EQ(m_lua.lua()["exitedOther"].get<EntityId>(), destroyed);
}

struct C_CreateMoverAfterPropagate {
    EntityId spawned_ = IREntity::kNullEntity;
};

TEST(CollisionContactTraceNamedCase, MoverCreatedAfterPropagateStartsAtOriginAndSweepsNextTick) {
    IRTime::TimeManager timeManager;
    IREntity::EntityManager entityManager;
    IRSystem::SystemManager systemManager;
    const EntityId platform = IREntity::createEntity(
        C_LocalTransform{vec3(0.0f)},
        C_ColliderIso3DAABB{vec3(0.6f)},
        C_CollisionLayer{kListenerLayer, kListenerLayer, true},
        C_ContactEvent{}
    );
    const EntityId request = IREntity::createEntity(C_CreateMoverAfterPropagate{});
    const IRSystem::SystemId spawn = IRSystem::createSystem<C_CreateMoverAfterPropagate>(
        "CreateMoverAfterPropagate",
        [](C_CreateMoverAfterPropagate &create) {
            if (create.spawned_ != IREntity::kNullEntity) {
                return;
            }
            create.spawned_ = IREntity::createEntity(
                C_LocalTransform{vec3(10.0f, 0.0f, 0.0f)},
                C_ColliderIso3DAABB{vec3(0.6f)},
                C_CollisionLayer{kListenerLayer, kListenerLayer, true},
                C_ContactEvent{},
                C_Velocity3D{vec3(0.0f)}
            );
        }
    );
    systemManager.registerPipeline(
        IRTime::Events::UPDATE,
        {IRSystem::createSystem<IRSystem::PROPAGATE_TRANSFORM>(),
         spawn,
         IRSystem::createSystem<IRSystem::COLLISION_EVENT_CLEAR>(),
         IRSystem::createSystem<IRSystem::COLLISION_NOTE_PLATFORM>()}
    );

    systemManager.executePipeline(IRTime::Events::UPDATE);
    const EntityId mover = IREntity::getComponent<C_CreateMoverAfterPropagate>(request).spawned_;
    ASSERT_NE(mover, IREntity::kNullEntity);
    EXPECT_EQ(IREntity::getComponent<C_WorldTransform>(mover).translation_, vec3(0.0f));
    EXPECT_TRUE(IREntity::getComponent<C_ContactEvent>(mover).entered_);
    EXPECT_EQ(IREntity::getComponent<C_ContactEvent>(mover).otherEntity_, platform);

    systemManager.executePipeline(IRTime::Events::UPDATE);
    EXPECT_EQ(
        IREntity::getComponent<C_WorldTransform>(mover).translation_,
        vec3(10.0f, 0.0f, 0.0f)
    );
    EXPECT_TRUE(IREntity::getComponent<C_ContactEvent>(mover).touching_);
    EXPECT_FALSE(IREntity::getComponent<C_ContactEvent>(mover).entered_);
}

TEST_F(LuaCollisionContactTraceTest, EnterFiresOnceForAPairWithOneListener) {
    auto result = m_lua.lua().safe_script(R"lua(
        enters = {}
        IRCollision.onOverlapEnter(256, 512, function(listener, other)
            table.insert(enters, { listener, other })
        end)
    )lua");
    ASSERT_TRUE(result.valid());
    const EntityId listener = makeCollider(vec3(0.0f), kListenerLayer, kOtherLayer);
    const EntityId silent = IREntity::createEntity(
        C_WorldTransform{vec3(0.5f, 0.0f, 0.0f), vec4(0.0f, 0.0f, 0.0f, 1.0f), vec3(1.0f)},
        C_ColliderIso3DAABB{vec3(0.6f)},
        C_CollisionLayer{kOtherLayer, kListenerLayer, true}
    );

    tick();
    tick();

    const sol::table enters = m_lua.lua()["enters"];
    ASSERT_EQ(enters.size(), 1u);
    EXPECT_EQ(enters[1].get<sol::table>()[1].get<EntityId>(), listener);
    EXPECT_EQ(enters[1].get<sol::table>()[2].get<EntityId>(), silent);
}

// The collider index's view of the detection: which colliders are sources,
// which can be hit, and who writes each listener's event.
class CollisionIndexedContactTest : public testing::Test {
  protected:
    using Detection = IRSystem::System<IRSystem::COLLISION_NOTE_PLATFORM>;

    CollisionIndexedContactTest()
        : m_detection{IRSystem::createSystem<IRSystem::COLLISION_NOTE_PLATFORM>()} {
        m_systemManager.registerPipeline(
            IRTime::Events::UPDATE,
            {IRSystem::createSystem<IRSystem::VELOCITY_3D>(),
             IRSystem::createSystem<IRSystem::PROPAGATE_TRANSFORM>(),
             m_detection}
        );
    }

    template <typename... Extra>
    static EntityId
    makeBox(vec3 position, std::uint32_t layer, std::uint32_t mask, Extra &&...extra) {
        return IREntity::createEntity(
            C_LocalTransform{position},
            C_ColliderIso3DAABB{vec3(0.5f)},
            C_CollisionLayer{layer, mask, true},
            std::forward<Extra>(extra)...
        );
    }

    void tick() {
        m_systemManager.executePipeline(IRTime::Events::UPDATE);
    }

    static const C_ContactEvent &contact(EntityId entity) {
        return IREntity::getComponent<C_ContactEvent>(entity);
    }

    static void moveTo(EntityId entity, vec3 position) {
        IREntity::getComponent<C_LocalTransform>(entity).translation_ = position;
    }

    IRTime::TimeManager m_timeManager;
    IREntity::EntityManager m_entityManager;
    IRSystem::SystemManager m_systemManager;
    IRSystem::SystemId m_detection;
};

TEST_F(CollisionIndexedContactTest, TwoOverlappingStaticCollidersNeverMeetUntilAMoverEntersOne) {
    const EntityId left =
        makeBox(vec3(0.0f), kListenerLayer, kListenerLayer, C_ContactEvent{}, C_Static{});
    const EntityId right = makeBox(
        vec3(0.8f, 0.0f, 0.0f),
        kListenerLayer,
        kListenerLayer,
        C_ContactEvent{},
        C_Static{}
    );
    const EntityId mover = makeBox(vec3(-5.0f, 0.0f, 0.0f), kListenerLayer, kListenerLayer);
    tick();
    EXPECT_FALSE(contact(left).touching_);
    EXPECT_FALSE(contact(right).touching_);

    moveTo(mover, vec3(-0.8f, 0.0f, 0.0f));
    tick();
    EXPECT_TRUE(contact(left).entered_);
    EXPECT_EQ(contact(left).otherEntity_, mover);
    EXPECT_EQ(contact(left).count_, 1u);
    EXPECT_FALSE(contact(right).touching_);
}

TEST_F(CollisionIndexedContactTest, AStaticListenerAgesThroughEnterStayExitAndIdle) {
    const EntityId trigger =
        makeBox(vec3(0.0f), kListenerLayer, kOtherLayer, C_ContactEvent{}, C_Static{});
    const EntityId mover = makeBox(vec3(0.5f, 0.0f, 0.0f), kOtherLayer, kListenerLayer);
    tick();
    EXPECT_TRUE(contact(trigger).entered_);
    tick();
    EXPECT_TRUE(contact(trigger).stayed_);
    EXPECT_FALSE(contact(trigger).entered_);

    moveTo(mover, vec3(9.0f, 0.0f, 0.0f));
    tick();
    EXPECT_TRUE(contact(trigger).exited_);
    EXPECT_FALSE(contact(trigger).touching_);
    EXPECT_EQ(contact(trigger).otherEntity_, IREntity::kNullEntity);
    EXPECT_EQ(contact(trigger).count_, 0u);
    tick();
    EXPECT_FALSE(contact(trigger).exited_);
    EXPECT_FALSE(contact(trigger).wasTouching_);
}

TEST_F(CollisionIndexedContactTest, AListenerDeclaredStaticWhileTouchingStillExits) {
    const EntityId listener = makeBox(vec3(0.0f), kListenerLayer, kOtherLayer, C_ContactEvent{});
    const EntityId mover = makeBox(vec3(0.5f, 0.0f, 0.0f), kOtherLayer, kListenerLayer);
    tick();
    tick();
    ASSERT_TRUE(contact(listener).stayed_);

    IREntity::setComponent(listener, C_Static{});
    tick();
    EXPECT_TRUE(contact(listener).stayed_);
    moveTo(mover, vec3(9.0f, 0.0f, 0.0f));
    tick();
    EXPECT_TRUE(contact(listener).exited_);
    tick();
    EXPECT_FALSE(contact(listener).exited_);
}

TEST_F(CollisionIndexedContactTest, AListenerDeclaredStaticOnItsExitTickClearsTheExit) {
    const EntityId listener = makeBox(vec3(0.0f), kListenerLayer, kOtherLayer, C_ContactEvent{});
    const EntityId mover = makeBox(vec3(0.5f, 0.0f, 0.0f), kOtherLayer, kListenerLayer);
    tick();
    tick();
    moveTo(mover, vec3(9.0f, 0.0f, 0.0f));
    tick();
    ASSERT_TRUE(contact(listener).exited_);

    IREntity::setComponent(listener, C_Static{});
    tick();
    EXPECT_FALSE(contact(listener).exited_);
}

TEST_F(CollisionIndexedContactTest, BornTouchingListenersThatTouchNothingExitOnTheirFirstTick) {
    const EntityId awake = makeBox(vec3(0.0f), kListenerLayer, kOtherLayer, C_ContactEvent{true});
    const EntityId still = makeBox(
        vec3(9.0f, 0.0f, 0.0f),
        kListenerLayer,
        kOtherLayer,
        C_ContactEvent{true},
        C_Static{}
    );
    tick();
    EXPECT_TRUE(contact(awake).exited_);
    EXPECT_TRUE(contact(still).exited_);
    EXPECT_FALSE(contact(awake).touching_);
    EXPECT_FALSE(contact(still).touching_);
    tick();
    EXPECT_FALSE(contact(awake).exited_);
    EXPECT_FALSE(contact(still).exited_);
}

TEST_F(CollisionIndexedContactTest, AFastNonListenerMeetsAThinListenerItPassedBetweenTicks) {
    const EntityId thin = IREntity::createEntity(
        C_LocalTransform{vec3(0.0f)},
        C_ColliderIso3DAABB{vec3(2.0f, 2.0f, 0.05f)},
        C_CollisionLayer{kListenerLayer, kOtherLayer, true},
        C_ContactEvent{}
    );
    const EntityId bullet =
        makeBox(vec3(0.0f, 0.0f, -8.0f), kOtherLayer, kListenerLayer, C_Velocity3D{vec3(0.0f)});
    tick();
    ASSERT_FALSE(contact(thin).touching_);

    moveTo(bullet, vec3(0.0f, 0.0f, 8.0f));
    tick();
    EXPECT_TRUE(contact(thin).entered_);
    EXPECT_EQ(contact(thin).otherEntity_, bullet);
    // The listener's side of the contact: the bullet came from above (-z).
    EXPECT_EQ(contact(thin).normal_, vec3(0.0f, 0.0f, -1.0f));
    tick();
    EXPECT_TRUE(contact(thin).exited_);
}

TEST_F(CollisionIndexedContactTest, APairNeedsBothMasksAndBothSolid) {
    const EntityId listener = makeBox(vec3(0.0f), kListenerLayer, kOtherLayer, C_ContactEvent{});
    makeBox(vec3(0.2f, 0.0f, 0.0f), kOtherLayer, 0u);
    makeBox(vec3(0.2f, 0.0f, 0.0f), kOtherLayer, 0u, C_Static{});
    IREntity::createEntity(
        C_LocalTransform{vec3(0.2f, 0.0f, 0.0f)},
        C_ColliderIso3DAABB{vec3(0.5f)},
        C_CollisionLayer{kOtherLayer, kListenerLayer, false},
        C_Static{}
    );
    tick();
    EXPECT_FALSE(contact(listener).touching_);

    const EntityId accepting =
        makeBox(vec3(0.2f, 0.0f, 0.0f), kOtherLayer, kListenerLayer, C_Static{});
    tick();
    EXPECT_TRUE(contact(listener).entered_);
    EXPECT_EQ(contact(listener).otherEntity_, accepting);
    EXPECT_EQ(contact(listener).count_, 1u);
}

TEST(CollisionContactTraceNamedCase, AnEntityCreatedAfterTheBuildIsFoundOnTheNextUpdate) {
    IRTime::TimeManager timeManager;
    IREntity::EntityManager entityManager;
    IRSystem::SystemManager systemManager;
    const EntityId platform = IREntity::createEntity(
        C_LocalTransform{vec3(0.0f)},
        C_ColliderIso3DAABB{vec3(0.6f)},
        C_CollisionLayer{kListenerLayer, kListenerLayer, true},
        C_ContactEvent{}
    );
    const EntityId request = IREntity::createEntity(C_CreateMoverAfterPropagate{});
    const IRSystem::SystemId spawn = IRSystem::createSystem<C_CreateMoverAfterPropagate>(
        "CreateColliderAfterBuild",
        [](C_CreateMoverAfterPropagate &create) {
            if (create.spawned_ != IREntity::kNullEntity) {
                return;
            }
            create.spawned_ = IREntity::createEntity(
                C_LocalTransform{vec3(0.5f, 0.0f, 0.0f)},
                C_ColliderIso3DAABB{vec3(0.6f)},
                C_CollisionLayer{kListenerLayer, kListenerLayer, true},
                C_ContactEvent{}
            );
        }
    );
    systemManager.registerPipeline(
        IRTime::Events::UPDATE,
        {IRSystem::createSystem<IRSystem::PROPAGATE_TRANSFORM>(),
         IRSystem::createSystem<IRSystem::BUILD_COLLIDER_INDEX>(),
         spawn,
         IRSystem::createSystem<IRSystem::COLLISION_NOTE_PLATFORM>()}
    );

    systemManager.executePipeline(IRTime::Events::UPDATE);
    const EntityId late = IREntity::getComponent<C_CreateMoverAfterPropagate>(request).spawned_;
    ASSERT_NE(late, IREntity::kNullEntity);
    EXPECT_FALSE(IREntity::getComponent<C_ContactEvent>(late).touching_);
    EXPECT_FALSE(IREntity::getComponent<C_ContactEvent>(platform).touching_);

    systemManager.executePipeline(IRTime::Events::UPDATE);
    EXPECT_TRUE(IREntity::getComponent<C_ContactEvent>(late).entered_);
    EXPECT_EQ(IREntity::getComponent<C_ContactEvent>(late).otherEntity_, platform);
    EXPECT_TRUE(IREntity::getComponent<C_ContactEvent>(platform).entered_);
}

TEST(CollisionContactTraceNamedCase, MovingAListenerAfterTheBuildAsserts) {
    IRTime::TimeManager timeManager;
    IREntity::EntityManager entityManager;
    IRSystem::SystemManager systemManager;
    const EntityId listener = IREntity::createEntity(
        C_WorldTransform{vec3(0.0f), vec4(0.0f, 0.0f, 0.0f, 1.0f), vec3(1.0f)},
        C_ColliderIso3DAABB{vec3(0.6f)},
        C_CollisionLayer{kListenerLayer, kListenerLayer, true},
        C_ContactEvent{}
    );
    bool move = false;
    const IRSystem::SystemId writer = IRSystem::createSystem<C_WorldTransform>(
        "MoveAfterBuild",
        [&move](C_WorldTransform &transform) { transform.translation_.x += move ? 1.0f : 0.0f; }
    );
    systemManager.registerPipeline(
        IRTime::Events::UPDATE,
        {IRSystem::createSystem<IRSystem::BUILD_COLLIDER_INDEX>(),
         writer,
         IRSystem::createSystem<IRSystem::COLLISION_NOTE_PLATFORM>()}
    );
    for (int i = 0; i < 2; ++i) {
        EXPECT_NO_THROW(systemManager.executePipeline(IRTime::Events::UPDATE));
    }
    ASSERT_FALSE(IREntity::getComponent<C_ContactEvent>(listener).touching_);

    move = true;
    EXPECT_THROW(systemManager.executePipeline(IRTime::Events::UPDATE), std::runtime_error);
}

TEST(CollisionContactTraceNamedCase, ALaunchBodyGroundsOnAColliderThatDoesNotListen) {
    IRTime::TimeManager timeManager;
    IREntity::EntityManager entityManager;
    IRSystem::SystemManager systemManager;
    systemManager.registerPipeline(
        IRTime::Events::UPDATE,
        {IRSystem::createSystem<IRSystem::VELOCITY_3D>(),
         IRSystem::createSystem<IRSystem::PROPAGATE_TRANSFORM>(),
         IRSystem::createSystem<IRSystem::COLLISION_NOTE_PLATFORM>(),
         IRSystem::createSystem<IRSystem::RHYTHMIC_LAUNCH>()}
    );
    const EntityId platform = IREntity::createEntity(
        C_LocalTransform{vec3(0.0f, 0.0f, 0.5f)},
        C_ColliderIso3DAABB{vec3(2.5f, 2.5f, 0.5f)},
        C_CollisionLayer{kOtherLayer, kListenerLayer, true},
        C_Static{}
    );
    const EntityId body = IREntity::createEntity(
        C_LocalTransform{vec3(0.0f, 0.0f, -3.0f)},
        C_Velocity3D{vec3(0.0f, 0.0f, 60.0f)},
        C_ColliderIso3DAABB{vec3(0.5f)},
        C_CollisionLayer{kListenerLayer, kOtherLayer, true},
        C_ContactEvent{},
        C_RhythmicLaunch{1000.0f, vec3(0.0f, 0.0f, -40.0f), 1.0f, 0.0f, false}
    );

    for (int i = 0; i < 10; ++i) {
        systemManager.executePipeline(IRTime::Events::UPDATE);
    }

    const C_RhythmicLaunch &launch = IREntity::getComponent<C_RhythmicLaunch>(body);
    EXPECT_TRUE(launch.grounded_);
    EXPECT_EQ(launch.lastPlatformEntity_, platform);
    EXPECT_FLOAT_EQ(IREntity::getComponent<C_LocalTransform>(body).translation_.z, -0.5f);
}

// The contact buffer and every listener's event are a function of the
// colliders, not of the worker count. 700 movers drift between static and
// awake neighbours, and the query tuning splits them into small tasks.
TEST(CollisionContactTraceWorkers, TwoWorkersProduceTheSerialBuffer) {
    struct Snapshot {
        std::vector<IRComponents::ContactRecord> records_;
        std::vector<C_ContactEvent> events_;
        std::uint64_t rows_;
        std::uint64_t pairs_;
    };
    constexpr int kColliders = 1400;
    constexpr int kTicks = 40;
    const auto run = [](int workers) {
        std::unique_ptr<IRJob::JobManager> jobs;
        if (workers > 0) {
            jobs = std::make_unique<IRJob::JobManager>(workers);
        }
        IRTime::TimeManager timeManager;
        IREntity::EntityManager entityManager;
        IRSystem::SystemManager systemManager;
        const IRSystem::SystemId detection =
            IRSystem::createSystem<IRSystem::COLLISION_NOTE_PLATFORM>();
        auto *params =
            IRSystem::getSystemParams<IRSystem::System<IRSystem::COLLISION_NOTE_PLATFORM>>(
                detection
            );
        params->queryTuning_.minItemsToParallelize_ = 1;
        params->queryTuning_.minChunk_ = 16;
        systemManager.registerPipeline(
            IRTime::Events::UPDATE,
            {IRSystem::createSystem<IRSystem::VELOCITY_3D>(),
             IRSystem::createSystem<IRSystem::PROPAGATE_TRANSFORM>(),
             detection}
        );
        std::vector<EntityId> listeners;
        for (int i = 0; i < kColliders; ++i) {
            const C_LocalTransform at{
                vec3(1.3f * static_cast<float>(i % 40), 1.1f * static_cast<float>(i / 40), 0.0f)
            };
            const C_ColliderIso3DAABB box{vec3(0.5f)};
            const C_CollisionLayer layer{kListenerLayer, kListenerLayer, true};
            const C_Velocity3D drift{vec3((i / 2) % 2 == 0 ? 2.0f : -2.0f, 0.7f, 0.0f)};
            switch (i % 4) {
            case 0:
                listeners.push_back(
                    IREntity::createEntity(at, box, layer, C_ContactEvent{}, drift)
                );
                break;
            case 1:
                listeners.push_back(
                    IREntity::createEntity(at, box, layer, C_ContactEvent{}, C_Static{})
                );
                break;
            case 2:
                IREntity::createEntity(at, box, layer, drift);
                break;
            default:
                IREntity::createEntity(at, box, layer, C_Static{});
                break;
            }
        }
        std::vector<Snapshot> ticks;
        for (int tick = 0; tick < kTicks; ++tick) {
            systemManager.executePipeline(IRTime::Events::UPDATE);
            Snapshot snapshot{
                IREntity::singleton<C_ContactBuffer>().records_,
                {},
                params->rows_,
                params->pairs_
            };
            for (const EntityId listener : listeners) {
                snapshot.events_.push_back(IREntity::getComponent<C_ContactEvent>(listener));
            }
            ticks.push_back(std::move(snapshot));
        }
        return ticks;
    };

    const std::vector<Snapshot> serial = run(0);
    const std::vector<Snapshot> parallel = run(2);

    std::size_t contacts = 0;
    for (int tick = 0; tick < kTicks; ++tick) {
        const Snapshot &a = serial[tick];
        const Snapshot &b = parallel[tick];
        contacts += a.records_.size();
        EXPECT_EQ(a.rows_, b.rows_) << "tick " << tick;
        EXPECT_EQ(a.pairs_, b.pairs_) << "tick " << tick;
        ASSERT_EQ(a.records_.size(), b.records_.size()) << "tick " << tick;
        for (std::size_t i = 0; i < a.records_.size(); ++i) {
            const auto fields = [](const IRComponents::ContactRecord &record) {
                return std::tie(
                    record.self_,
                    record.other_,
                    record.time_,
                    record.axis_,
                    record.sign_,
                    record.selfLayer_,
                    record.otherLayer_
                );
            };
            ASSERT_EQ(fields(a.records_[i]), fields(b.records_[i]))
                << "record " << i << " tick " << tick;
        }
        for (std::size_t i = 0; i < a.events_.size(); ++i) {
            const auto fields = [](const C_ContactEvent &event) {
                return std::tie(
                    event.entered_,
                    event.stayed_,
                    event.exited_,
                    event.touching_,
                    event.otherEntity_,
                    event.first_,
                    event.count_,
                    event.time_
                );
            };
            ASSERT_EQ(fields(a.events_[i]), fields(b.events_[i]))
                << "listener " << i << " tick " << tick;
        }
    }
    EXPECT_GT(contacts, 0u);
}

} // namespace
