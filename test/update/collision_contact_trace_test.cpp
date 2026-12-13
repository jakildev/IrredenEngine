#include <gtest/gtest.h>

#include <irreden/ir_entity.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_time.hpp>
#include <irreden/script/lua_script.hpp>
#include <irreden/time/time_manager.hpp>

#include <irreden/common/components/component_local_transform.hpp>
#include <irreden/common/components/component_world_transform.hpp>
#include <irreden/update/components/component_collider_iso3d_aabb.hpp>
#include <irreden/update/components/component_collision_layer.hpp>
#include <irreden/update/components/component_contact_event.hpp>
#include <irreden/update/components/component_velocity_3d.hpp>
#include <irreden/update/systems/system_collision_event_clear.hpp>
#include <irreden/update/systems/system_collision_note_platform.hpp>
#include <irreden/update/systems/system_dispatch_lua_overlap.hpp>
#include <irreden/update/systems/system_propagate_transform.hpp>
#include <irreden/update/systems/system_velocity.hpp>

#include <sol/sol.hpp>

#include <cstdint>
#include <set>
#include <utility>
#include <vector>

namespace {

using IRComponents::C_ColliderIso3DAABB;
using IRComponents::C_CollisionLayer;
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
        for (const auto &entry : dispatch->previousPairs_) {
            const auto &pair = entry.second;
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

TEST_F(CollisionContactTraceTest, TwoOverlapsKeepTheLastVisitedContact) {
    const EntityId listener = makeCollider(vec3(0.0f), false);
    makeCollider(vec3(-0.25f, 0.0f, 0.0f), false);
    const EntityId lastCollider = makeCollider(vec3(0.25f, 0.0f, 0.0f), false);

    tick();

    const auto &event = IREntity::getComponent<C_ContactEvent>(listener);
    ASSERT_TRUE(event.entered_);
    EXPECT_EQ(event.otherEntity_, lastCollider);
}

class CollisionContactTraceLuaTest : public testing::Test {
  protected:
    CollisionContactTraceLuaTest()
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

TEST_F(CollisionContactTraceLuaTest, ThreeSimultaneousLuaEntersAreASet) {
    auto result = m_lua.lua().safe_script(R"lua(
        enters = {}
        IRCollision.onOverlapEnter(256, 512, function(listener, other)
            enters[other] = true
        end)
    )lua");
    ASSERT_TRUE(result.valid());

    makeCollider(vec3(0.0f), kListenerLayer, kOtherLayer);
    const EntityId left = makeCollider(vec3(-0.9f, 0.0f, 0.0f), kOtherLayer, kListenerLayer);
    const EntityId middle = makeCollider(vec3(0.0f), kOtherLayer, kListenerLayer);
    const EntityId right = makeCollider(vec3(0.9f, 0.0f, 0.0f), kOtherLayer, kListenerLayer);

    tick();

    const sol::table enters = m_lua.lua()["enters"];
    EXPECT_TRUE(enters[left].get_or(false));
    EXPECT_TRUE(enters[middle].get_or(false));
    EXPECT_TRUE(enters[right].get_or(false));
    std::size_t count = 0;
    for (const auto &entry : enters) {
        ++count;
    }
    EXPECT_EQ(count, 3u);
}

TEST_F(CollisionContactTraceLuaTest, DestroyedColliderIdReachesExitHandler) {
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
