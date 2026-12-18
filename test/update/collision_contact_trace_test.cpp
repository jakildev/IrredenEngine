#include <gtest/gtest.h>

#include <irreden/ir_entity.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_time.hpp>
#include <irreden/script/lua_script.hpp>
#include <irreden/time/time_manager.hpp>

#include <irreden/entity/components/component_local_transform.hpp>
#include <irreden/entity/components/component_world_transform.hpp>
#include <irreden/update/components/component_collider_iso3d_aabb.hpp>
#include <irreden/update/components/component_collision_layer.hpp>
#include <irreden/update/components/component_contact_buffer.hpp>
#include <irreden/update/components/component_contact_event.hpp>
#include <irreden/update/components/component_contact_event_lua.hpp>
#include <irreden/update/components/component_velocity_3d.hpp>
#include <irreden/update/systems/system_collision_event_clear.hpp>
#include <irreden/update/systems/system_collision_note_platform.hpp>
#include <irreden/update/systems/system_dispatch_lua_overlap.hpp>
#include <irreden/update/systems/system_propagate_transform.hpp>
#include <irreden/update/systems/system_velocity.hpp>

#include <sol/sol.hpp>

#include <cstdint>
#include <set>
#include <tuple>
#include <utility>
#include <vector>

namespace {

using IRComponents::C_ColliderIso3DAABB;
using IRComponents::C_CollisionLayer;
using IRComponents::C_ContactBuffer;
using IRComponents::C_ContactEvent;
using IRComponents::C_LocalTransform;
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
                const vec3 relativeMotion = displacementA - displacementB;
                if (!IRSystem::detail::broadPhaseIsoDepthSwept(
                        transformA,
                        colliderA,
                        transformB,
                        colliderB,
                        relativeMotion
                    )) {
                    continue;
                }
                vec3 minA(0.0f);
                vec3 maxA(0.0f);
                vec3 minB(0.0f);
                vec3 maxB(0.0f);
                if (IRSystem::detail::narrowPhaseAabbSwept(
                        transformA,
                        colliderA,
                        transformB,
                        colliderB,
                        relativeMotion,
                        minA,
                        maxA,
                        minB,
                        maxB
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

TEST_F(CollisionContactTraceTest, SeededLatticeMatchesPairReferenceFor120Ticks) {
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

    EntityId makeCollider(vec3 current, vec3 previous, bool moving) {
        C_ContactEvent event;
        event.previousTranslation_ = previous;
        event.hasPreviousTranslation_ = true;
        if (moving) {
            return IREntity::createEntity(
                C_WorldTransform{current, vec4(0.0f, 0.0f, 0.0f, 1.0f), vec3(1.0f)},
                C_ColliderIso3DAABB{vec3(0.55f)},
                C_CollisionLayer{kListenerLayer, kListenerLayer, true},
                event,
                C_Velocity3D{vec3(0.0f)}
            );
        }
        return IREntity::createEntity(
            C_WorldTransform{current, vec4(0.0f, 0.0f, 0.0f, 1.0f), vec3(1.0f)},
            C_ColliderIso3DAABB{vec3(0.55f)},
            C_CollisionLayer{kListenerLayer, kListenerLayer, true},
            event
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

} // namespace
