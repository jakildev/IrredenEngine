#include <gtest/gtest.h>

#include <irreden/ir_entity.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_time.hpp>
#include <irreden/script/lua_script.hpp>
#include <irreden/time/time_manager.hpp>

#include <irreden/entity/components/component_world_transform.hpp>
#include <irreden/entity/components/component_local_transform.hpp>
#include <irreden/common/components/component_local_transform_lua.hpp>
#include <irreden/system/components/component_cadence_class.hpp>
#include <irreden/update/components/component_acceleration_3d.hpp>
#include <irreden/update/components/component_body_contact_response.hpp>
#include <irreden/update/components/component_collider_iso3d_aabb.hpp>
#include <irreden/update/components/component_collision_layer.hpp>
#include <irreden/update/components/component_collision_response.hpp>
#include <irreden/update/components/component_contact_buffer.hpp>
#include <irreden/update/components/component_contact_event.hpp>
#include <irreden/update/components/component_contact_event_lua.hpp>
#include <irreden/update/components/component_spring_platform.hpp>
#include <irreden/update/components/component_spring_platform_lua.hpp>
#include <irreden/update/components/component_velocity_3d.hpp>
#include <irreden/update/systems/system_acceleration.hpp>
#include <irreden/update/systems/system_collision_note_platform.hpp>
#include <irreden/update/systems/system_collision_response.hpp>
#include <irreden/update/systems/system_dispatch_lua_overlap.hpp>
#include <irreden/update/systems/system_propagate_transform.hpp>
#include <irreden/update/systems/system_velocity.hpp>

#include <sol/sol.hpp>

#include "common/allocation_counter.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <random>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace {

using IRComponents::C_ColliderIso3DAABB;
using IRComponents::C_CollisionLayer;
using IRComponents::C_ContactBuffer;
using IRComponents::C_ContactEvent;
using IRComponents::C_SpringPlatform;
using IRComponents::C_WorldTransform;
using IREntity::EntityId;
using IRMath::vec3;
using IRMath::vec4;

// Arcade-style raw integer layers (deliberately NOT the four built-in
// COLLISION_LAYER_* bits) — exercises the raw-int handler path the issue
// requires so creations aren't limited to the named layers.
constexpr std::uint32_t kProjectile = 1u << 4;
constexpr std::uint32_t kEnemy = 1u << 5;
constexpr std::uint32_t kPickup = 1u << 6;
constexpr std::uint32_t kPlayer = 1u << 7;

// Owns the EntityManager + SystemManager + LuaScript needed to drive the
// collision overlap surface end-to-end. Declaration order matters — the Lua
// state destructs last, keeping the lua_State open while handler closures in
// m_system_manager finish lua_unref (same rationale as lua_pipeline_register_test).
class LuaCollisionBindingsTest : public testing::Test {
  protected:
    LuaCollisionBindingsTest()
        : m_lua{}
        , m_entity_manager{}
        , m_system_manager{} {
        m_lua.bindLuaDrivenEcs();
        // COLLISION_NOTE_PLATFORM creates the shared contact buffer; the
        // dispatch system makes its params reachable from IRCollision.
        m_lua.registerPrefabSystems<
            IRSystem::COLLISION_NOTE_PLATFORM,
            IRSystem::DISPATCH_LUA_OVERLAP>();

        sol::state &lua = m_lua.lua();
        lua["PROJECTILE"] = kProjectile;
        lua["ENEMY"] = kEnemy;
        lua["PICKUP"] = kPickup;
        lua["PLAYER"] = kPlayer;
    }

    EntityId makeCollider(vec3 pos, std::uint32_t layer, std::uint32_t collidesWith) {
        return IREntity::createEntity(
            C_WorldTransform{pos, vec4(0.0f, 0.0f, 0.0f, 1.0f), vec3(1.0f)},
            C_ColliderIso3DAABB{vec3(0.5f)},
            C_CollisionLayer{layer, collidesWith, true},
            C_ContactEvent{}
        );
    }

    void buildPipeline() {
        m_lua.lua().script(R"lua(
            IRSystem.registerPipeline(IRTime.UPDATE, {
                IRSystem.systemId(IRSystem.SystemName.COLLISION_NOTE_PLATFORM),
                IRSystem.systemId(IRSystem.SystemName.DISPATCH_LUA_OVERLAP),
            })
        )lua");
    }

    void tick() {
        m_system_manager.executePipeline(IRTime::Events::UPDATE);
    }

    IRScript::LuaScript m_lua;
    IRTime::TimeManager m_time_manager;
    IREntity::EntityManager m_entity_manager;
    IRSystem::SystemManager m_system_manager;
};

// ---- Layer enum table ------------------------------------------------------

TEST_F(LuaCollisionBindingsTest, LayerTableMirrorsCppEnum) {
    sol::state &lua = m_lua.lua();
    EXPECT_EQ(
        lua.script("return IRCollision.Layer.COLLISION_LAYER_DEFAULT").get<std::uint32_t>(),
        static_cast<std::uint32_t>(IRComponents::COLLISION_LAYER_DEFAULT)
    );
    EXPECT_EQ(
        lua.script("return IRCollision.Layer.COLLISION_LAYER_NOTE_PLATFORM").get<std::uint32_t>(),
        static_cast<std::uint32_t>(IRComponents::COLLISION_LAYER_NOTE_PLATFORM)
    );
    EXPECT_EQ(
        lua.script("return IRCollision.Layer.COLLISION_LAYER_PARTICLE").get<std::uint32_t>(),
        static_cast<std::uint32_t>(IRComponents::COLLISION_LAYER_PARTICLE)
    );
}

TEST_F(LuaCollisionBindingsTest, SleepWakeSurfaceIsReachableAndIdempotent) {
    const EntityId entity = makeCollider(vec3(0.0f), kPlayer, kProjectile);
    sol::state &lua = m_lua.lua();
    lua["sleep_entity"] = entity;

    EXPECT_FALSE(lua.script("return IRCollision.isSleeping(sleep_entity)").get<bool>());
    auto result = lua.safe_script("IRCollision.wake(sleep_entity)");
    ASSERT_TRUE(result.valid());
    IREntity::flushStructuralChanges();
    EXPECT_FALSE(lua.script("return IRCollision.isSleeping(sleep_entity)").get<bool>());
}

TEST_F(LuaCollisionBindingsTest, LuaEvalWriterExcludesSleepingBodyAndLuaWakeClearsIt) {
    const EntityId body = IREntity::createEntity(
        IRComponents::C_LocalTransform{vec3(0.0f, 0.0f, -0.5f)},
        IRComponents::C_Velocity3D{vec3(0.0f)},
        IRComponents::C_Acceleration3D{0.0f, 0.0f, 60.0f},
        C_ColliderIso3DAABB{vec3(0.5f)},
        C_CollisionLayer{IRComponents::COLLISION_LAYER_PARTICLE, 0u, true},
        IRComponents::C_CollisionResponse{0.0f, 0.0f, true, 0.0f}
    );
    m_system_manager.registerPipeline(
        IRTime::Events::UPDATE,
        {IRSystem::createSystem<IRSystem::ACCELERATION_3D>(),
         IRSystem::createSystem<IRSystem::VELOCITY_3D>(),
         IRSystem::createSystem<IRSystem::PROPAGATE_TRANSFORM>(),
         IRSystem::createSystem<IRSystem::COLLISION_RESPONSE>()}
    );
    for (std::uint32_t result = 0; result < IRPrefab::Collision::kCollisionSleepRestTicks + 4u &&
                                   !IRPrefab::Collision::isSleeping(body);
         ++result) {
        tick();
    }
    ASSERT_TRUE(IRPrefab::Collision::isSleeping(body));

    sol::state &lua = m_lua.lua();
    m_lua.registerTypeFromTraits<IRComponents::C_LocalTransform>();
    auto systemResult = lua.safe_script(
        R"lua(
        return IRSystem.registerSystem({
            name = 'SleepingPoseWriter',
            components = { IRComponent.C_LocalTransform },
            tick = function(arch)
                for i = 0, arch.length - 1 do
                    local row = arch.C_LocalTransform:at(i)
                    row.translation = { x = 20.0, y = 0.0, z = -0.5 }
                end
            end,
        })
    )lua",
        sol::script_pass_on_error
    );
    ASSERT_TRUE(systemResult.valid()) << sol::error{systemResult}.what();
    const IRSystem::SystemId poseWriter = systemResult.get<lua_Integer>();
    const vec3 sleepingTranslation =
        IREntity::getComponent<IRComponents::C_LocalTransform>(body).translation_;
    m_system_manager.executeSystem(poseWriter);
    EXPECT_EQ(
        IREntity::getComponent<IRComponents::C_LocalTransform>(body).translation_,
        sleepingTranslation
    );

    lua["sleep_entity"] = body;
    auto result = lua.safe_script("IRCollision.wake(sleep_entity)");
    ASSERT_TRUE(result.valid());
    IREntity::flushStructuralChanges();

    EXPECT_FALSE(lua.script("return IRCollision.isSleeping(sleep_entity)").get<bool>());
    EXPECT_TRUE(IREntity::getComponentOptional<IRComponents::C_ColliderMover>(body));
    m_system_manager.executeSystem(poseWriter);
    EXPECT_EQ(
        IREntity::getComponent<IRComponents::C_LocalTransform>(body).translation_,
        vec3(20.0f, 0.0f, -0.5f)
    );
}

TEST_F(LuaCollisionBindingsTest, HeldPairDoesNotFabricateLuaEdges) {
    m_lua.lua().script(R"lua(
        enters = 0
        exits = 0
        IRCollision.onOverlapEnter(PROJECTILE, ENEMY, function(a, b) enters = enters + 1 end)
        IRCollision.onOverlapExit(PROJECTILE, ENEMY, function(a, b) exits = exits + 1 end)
    )lua");
    auto *dispatch = IRSystem::getSystemParams<IRSystem::System<IRSystem::DISPATCH_LUA_OVERLAP>>(
        IRSystem::findSystem(IRSystem::DISPATCH_LUA_OVERLAP)
    );
    ASSERT_NE(dispatch, nullptr);
    C_ContactBuffer buffer;
    buffer.records_.push_back(
        IRComponents::ContactRecord{10u, 20u, 0.0f, 0, 1, kProjectile, kEnemy}
    );
    buffer.records_.push_back(
        IRComponents::ContactRecord{10u, 30u, 0.0f, 2, 1, kProjectile, kEnemy}
    );
    dispatch->tick(buffer);
    EXPECT_EQ(m_lua.lua()["enters"].get<int>(), 2);
    EXPECT_EQ(m_lua.lua()["exits"].get<int>(), 0);

    buffer.records_.clear();
    buffer.records_.push_back(
        IRComponents::ContactRecord{10u, 30u, 0.0f, 0, 1, kProjectile, kEnemy}
    );
    buffer.heldPairs_.push_back(IRComponents::HeldContactPair{10u, 20u, kProjectile, kEnemy});
    buffer.heldPairsChanged_ = true;
    dispatch->tick(buffer);
    EXPECT_EQ(m_lua.lua()["enters"].get<int>(), 2);
    EXPECT_EQ(m_lua.lua()["exits"].get<int>(), 0);

    buffer.records_.clear();
    dispatch->tick(buffer);
    EXPECT_EQ(m_lua.lua()["enters"].get<int>(), 2);
    EXPECT_EQ(m_lua.lua()["exits"].get<int>(), 1);

    buffer.heldPairs_.clear();
    buffer.heldPairsChanged_ = true;
    dispatch->tick(buffer);
    EXPECT_EQ(m_lua.lua()["enters"].get<int>(), 2);
    EXPECT_EQ(m_lua.lua()["exits"].get<int>(), 2);
}

// ---- Acceptance criteria: projectile-vs-enemy AND pickup-vs-player ---------

// The headline acceptance criterion: two distinct Lua handlers, keyed by
// layer pair, both fire on overlap and both receive the two entity ids in the
// registered argument order.
TEST_F(LuaCollisionBindingsTest, ProjectileEnemyAndPickupPlayerOverlapsFireFromLua) {
    m_lua.lua().script(R"lua(
        _log = {}
        IRCollision.onOverlapEnter(PROJECTILE, ENEMY, function(a, b)
            table.insert(_log, { tag = "proj_enemy", a = a, b = b })
        end)
        IRCollision.onOverlapEnter(PICKUP, PLAYER, function(a, b)
            table.insert(_log, { tag = "pickup_player", a = a, b = b })
        end)
    )lua");

    // Two overlapping pairs, far enough apart (and on non-colliding layers)
    // that the pairs never cross.
    const EntityId projectile = makeCollider(vec3(0.0f), kProjectile, kEnemy);
    const EntityId enemy = makeCollider(vec3(0.0f), kEnemy, kProjectile);
    const EntityId pickup = makeCollider(vec3(20.0f), kPickup, kPlayer);
    const EntityId player = makeCollider(vec3(20.0f), kPlayer, kPickup);

    buildPipeline();
    tick();

    sol::table log = m_lua.lua()["_log"];
    ASSERT_EQ(log.size(), 2u);

    bool sawProjEnemy = false;
    bool sawPickupPlayer = false;
    for (std::size_t i = 1; i <= log.size(); ++i) {
        sol::table entry = log[i];
        const std::string tag = entry["tag"];
        const EntityId a = entry["a"].get<EntityId>();
        const EntityId b = entry["b"].get<EntityId>();
        if (tag == "proj_enemy") {
            sawProjEnemy = true;
            // Argument order matches the registered (PROJECTILE, ENEMY) order,
            // independent of which entity id is numerically smaller.
            EXPECT_EQ(a, projectile);
            EXPECT_EQ(b, enemy);
        } else if (tag == "pickup_player") {
            sawPickupPlayer = true;
            EXPECT_EQ(a, pickup);
            EXPECT_EQ(b, player);
        } else {
            ADD_FAILURE() << "unexpected overlap tag: " << tag;
        }
    }
    EXPECT_TRUE(sawProjEnemy);
    EXPECT_TRUE(sawPickupPlayer);
}

// Enter fires exactly once for a sustained overlap (not every frame), and exit
// fires the frame the overlap ends.
TEST_F(LuaCollisionBindingsTest, EnterFiresOnceExitFiresWhenOverlapEnds) {
    m_lua.lua().script(R"lua(
        enters = 0
        exits = 0
        IRCollision.onOverlapEnter(PROJECTILE, ENEMY, function(a, b) enters = enters + 1 end)
        IRCollision.onOverlapExit (PROJECTILE, ENEMY, function(a, b) exits = exits + 1 end)
    )lua");

    const EntityId projectile = makeCollider(vec3(0.0f), kProjectile, kEnemy);
    makeCollider(vec3(0.0f), kEnemy, kProjectile);
    buildPipeline();

    // Frame 1: overlap begins → one ENTER, no EXIT.
    tick();
    EXPECT_EQ(m_lua.lua()["enters"].get<int>(), 1);
    EXPECT_EQ(m_lua.lua()["exits"].get<int>(), 0);

    // Frame 2: still overlapping → no new ENTER (sustained), no EXIT.
    tick();
    EXPECT_EQ(m_lua.lua()["enters"].get<int>(), 1);
    EXPECT_EQ(m_lua.lua()["exits"].get<int>(), 0);

    // Move the projectile away → overlap ends this frame.
    IREntity::getComponent<C_WorldTransform>(projectile).translation_ = vec3(100.0f);
    tick();
    EXPECT_EQ(m_lua.lua()["enters"].get<int>(), 1);
    EXPECT_EQ(m_lua.lua()["exits"].get<int>(), 1);
}

// A pair evaluated every fourth update stands in between, so each callback
// still fires once: in the update that evaluates the pair, on either clock.
TEST_F(LuaCollisionBindingsTest, CallbacksFireOncePerContactAtCadenceFour) {
    m_lua.lua().script(R"lua(
        enters = 0
        exits = 0
        IRCollision.onOverlapEnter(PROJECTILE, ENEMY, function(a, b) enters = enters + 1 end)
        IRCollision.onOverlapExit(PROJECTILE, ENEMY, function(a, b) exits = exits + 1 end)
    )lua");
    IRSystem::setCadenceClass(1, 4);
    const EntityId projectile = makeCollider(vec3(0.0f), kProjectile, kEnemy);
    const EntityId enemy = makeCollider(vec3(0.5f, 0.0f, 0.0f), kEnemy, kProjectile);
    IREntity::setComponent(projectile, IRComponents::C_CadenceClass<1>{});
    IREntity::setComponent(enemy, IRComponents::C_CadenceClass<1>{});
    buildPipeline();

    const auto expectCalls = [&](int update, int enters, int exits) {
        EXPECT_EQ(m_lua.lua()["enters"].get<int>(), enters) << "update " << update;
        EXPECT_EQ(m_lua.lua()["exits"].get<int>(), exits) << "update " << update;
    };
    for (int update = 1; update <= 13; ++update) {
        tick();
        expectCalls(update, update >= 4 ? 1 : 0, 0);
    }
    IREntity::getComponent<C_WorldTransform>(enemy).translation_ = vec3(20.0f, 0.0f, 0.0f);
    for (int update = 14; update <= 21; ++update) {
        tick();
        expectCalls(update, 1, update >= 16 ? 1 : 0);
    }

    const EntityId fast = makeCollider(vec3(20.0f, 0.0f, 0.0f), kProjectile, kEnemy);
    tick();
    expectCalls(22, 2, 1);
    tick();
    tick();
    expectCalls(24, 2, 1);
    IREntity::getComponent<C_WorldTransform>(fast).translation_ = vec3(40.0f, 0.0f, 0.0f);
    tick();
    expectCalls(25, 2, 2);
}

// Two bodies that respond to each other raise one enter and one exit for the
// pair, whichever of them listens, and still one when both do.
TEST_F(LuaCollisionBindingsTest, ResolvedBodyPairEntersAndExitsOnceForAnyListener) {
    using namespace IRComponents;
    IRTime::TimeManager timeManager;
    m_lua.lua().script(R"lua(
        enters = 0
        exits = 0
        IRCollision.onOverlapEnter(PLAYER, ENEMY, function(a, b) enters = enters + 1 end)
        IRCollision.onOverlapExit(PLAYER, ENEMY, function(a, b) exits = exits + 1 end)
    )lua");
    m_system_manager.registerPipeline(
        IRTime::Events::UPDATE,
        {IRSystem::createSystem<IRSystem::VELOCITY_3D>(),
         IRSystem::createSystem<IRSystem::PROPAGATE_TRANSFORM>(),
         IRSystem::findSystem(IRSystem::COLLISION_NOTE_PLATFORM),
         IRSystem::createSystem<IRSystem::COLLISION_RESPONSE>(),
         IRSystem::findSystem(IRSystem::DISPATCH_LUA_OVERLAP)}
    );
    const auto spawnBody =
        [](float x, float velocity, std::uint32_t layer, std::uint32_t mask, bool listens) {
            const EntityId body = IREntity::createEntity(
                C_LocalTransform{vec3(x, 0, 0)},
                C_Velocity3D{velocity, 0.0f, 0.0f},
                C_ColliderIso3DAABB{vec3(0.5f)},
                C_CollisionLayer{layer, mask, true},
                C_CollisionResponse{1.0f, 0.0f, false},
                C_BodyContactResponse{}
            );
            if (listens) {
                IREntity::setComponent(body, C_ContactEvent{});
            }
            return body;
        };
    const auto edges = [this]() {
        return std::pair<int, int>{
            m_lua.lua()["enters"].get<int>(),
            m_lua.lua()["exits"].get<int>()
        };
    };
    int rounds = 0;
    for (const auto &[firstListens, secondListens] :
         {std::pair{true, false}, std::pair{false, true}, std::pair{true, true}}) {
        const EntityId first = spawnBody(-2.0f, 6.0f, kPlayer, kEnemy, firstListens);
        const EntityId second = spawnBody(2.0f, -6.0f, kEnemy, kPlayer, secondListens);
        for (int i = 0; i < 60; ++i) {
            tick();
        }
        ++rounds;
        EXPECT_EQ(edges(), (std::pair{rounds, rounds}));
        IREntity::destroyEntity(first);
        IREntity::destroyEntity(second);
        m_entity_manager.destroyMarkedEntities();
        tick();
        EXPECT_EQ(edges(), (std::pair{rounds, rounds}));
    }
}

// A handler keyed by a layer pair that never overlaps must not fire.
TEST_F(LuaCollisionBindingsTest, UnmatchedLayerPairDoesNotFire) {
    m_lua.lua().script(R"lua(
        fired = 0
        IRCollision.onOverlapEnter(PROJECTILE, PLAYER, function(a, b) fired = fired + 1 end)
    )lua");

    // Projectile overlaps the enemy, not the player — and projectile's mask
    // doesn't include PLAYER, so no PROJECTILE/PLAYER pair is ever produced.
    makeCollider(vec3(0.0f), kProjectile, kEnemy);
    makeCollider(vec3(0.0f), kEnemy, kProjectile);
    buildPipeline();
    tick();

    EXPECT_EQ(m_lua.lua()["fired"].get<int>(), 0);
}

// The C_ContactEvent type's two constructors: a default event, and one born
// touching (touching_ and wasTouching_ set, so its first overlap is a stay).
TEST_F(LuaCollisionBindingsTest, ContactEventConstructorsReachLua) {
    IRScript::bindLuaType<C_ContactEvent>(m_lua);
    sol::state &lua = m_lua.lua();
    auto plain = lua.safe_script("return C_ContactEvent.new()");
    ASSERT_TRUE(plain.valid());
    const C_ContactEvent idle = plain.get<C_ContactEvent>();
    EXPECT_FALSE(idle.touching_);
    EXPECT_FALSE(idle.wasTouching_);
    auto born = lua.safe_script("return C_ContactEvent.new(true)");
    ASSERT_TRUE(born.valid());
    const C_ContactEvent touching = born.get<C_ContactEvent>();
    EXPECT_TRUE(touching.touching_);
    EXPECT_TRUE(touching.wasTouching_);
    EXPECT_FALSE(touching.entered_);
    auto apart = lua.safe_script("return C_ContactEvent.new(false)");
    ASSERT_TRUE(apart.valid());
    EXPECT_FALSE(apart.get<C_ContactEvent>().touching_);
}

// The C_SpringPlatform type's fifteen-argument constructor builds a platform
// that catches (startLocked_ false); the sixteen-argument one with a trailing
// true is born locked under a resting body.
TEST_F(LuaCollisionBindingsTest, SpringPlatformStartLockedConstructorReachesLua) {
    m_lua.registerType<IRMath::vec3, IRMath::vec3(float, float, float)>("vec3");
    m_lua.registerType<IRMath::ColorHSV, IRMath::ColorHSV(float, float, float, float)>("ColorHSV");
    IRScript::bindLuaType<C_SpringPlatform>(m_lua);
    sol::state &lua = m_lua.lua();
    lua.script(R"lua(
        function makePlatform(...)
            return C_SpringPlatform.new(
                150.0, 12.0, 6.0, 0.6, 0.25, 0.9, 4, 3, 0.4, 0.2,
                vec3.new(0.0, 0.0, 1.0),
                ColorHSV.new(0.0, 0.0, -0.2, 0.0),
                ColorHSV.new(0.1, 0.0, 0.0, 0.0),
                0.3, 0.4, ...
            )
        end
    )lua");

    auto catching = lua.safe_script("return makePlatform()");
    ASSERT_TRUE(catching.valid());
    const C_SpringPlatform plain = catching.get<C_SpringPlatform>();
    EXPECT_FALSE(plain.startLocked_);
    EXPECT_EQ(plain.state_, IRComponents::SPRING_IDLE);
    EXPECT_FLOAT_EQ(plain.stiffness_, 150.0f);
    EXPECT_FLOAT_EQ(plain.colorMinSaturation_, 0.4f);

    auto born = lua.safe_script("return makePlatform(true)");
    ASSERT_TRUE(born.valid());
    const C_SpringPlatform locked = born.get<C_SpringPlatform>();
    EXPECT_TRUE(locked.startLocked_);
    EXPECT_FLOAT_EQ(locked.stiffness_, 150.0f);
    EXPECT_FLOAT_EQ(locked.lockRatio_, 0.6f);
    EXPECT_EQ(locked.maxCatchOscillations_, 3);
    EXPECT_FLOAT_EQ(locked.direction_.z, 1.0f);
    EXPECT_FLOAT_EQ(locked.lockColorShift_.value_, -0.2f);
    EXPECT_FLOAT_EQ(locked.releaseColorShift_.hue_, 0.1f);
    EXPECT_FLOAT_EQ(locked.colorMinValue_, 0.3f);
    EXPECT_FLOAT_EQ(locked.colorMinSaturation_, 0.4f);

    auto unlocked = lua.safe_script("return makePlatform(false)");
    ASSERT_TRUE(unlocked.valid());
    EXPECT_FALSE(unlocked.get<C_SpringPlatform>().startLocked_);
}

// ---- Pair-list capacity ----------------------------------------------------

using OverlapSystem = IRSystem::System<IRSystem::DISPATCH_LUA_OVERLAP>;

// A system without the hook compiles here too, and then fails on its row calls.
template <typename SystemType> void runSetupHook(SystemType &system) {
    if constexpr (requires { system.beginTick(); }) {
        system.beginTick();
    }
}

IRComponents::ContactRecord
contactBetween(EntityId self, EntityId other, std::uint32_t selfLayer, std::uint32_t otherLayer) {
    return IRComponents::ContactRecord{self, other, 0.0f, 0, 1, selfLayer, otherLayer};
}

// Pair `index` of a synthetic batch: entity `2 * index + 1` touches the next id.
void appendPairRecord(C_ContactBuffer &buffer, std::size_t index, bool listenerIsLower) {
    const EntityId lower = 2 * index + 1;
    buffer.records_.push_back(
        listenerIsLower ? contactBetween(lower, lower + 1, kProjectile, kEnemy)
                        : contactBetween(lower + 1, lower, kEnemy, kProjectile)
    );
}

void appendHeldPair(C_ContactBuffer &buffer, std::size_t index) {
    const EntityId lower = 2 * index + 1;
    buffer.heldPairs_.push_back(
        IRComponents::HeldContactPair{lower, lower + 1, kProjectile, kEnemy}
    );
}

enum class BatchShape {
    TWO_SIDED,
    ONE_SIDED,
    TRIPLICATE,
    HELD_ONLY,
    RECORDS_AND_HELD,
    TWO_SIDED_WITH_HANDLERS
};

// Refills `buffer` for `count` touching pairs and returns the unique pairs in it.
std::size_t fillBatch(C_ContactBuffer &buffer, BatchShape shape, std::size_t count) {
    buffer.records_.clear();
    buffer.heldPairs_.clear();
    buffer.heldPairsChanged_ = true;
    for (std::size_t index = 0; index < count; ++index) {
        switch (shape) {
        case BatchShape::TWO_SIDED:
        case BatchShape::TWO_SIDED_WITH_HANDLERS:
            appendPairRecord(buffer, index, true);
            appendPairRecord(buffer, index, false);
            break;
        case BatchShape::ONE_SIDED:
            appendPairRecord(buffer, index, true);
            break;
        case BatchShape::TRIPLICATE:
            for (int copy = 0; copy < 3; ++copy) {
                appendPairRecord(buffer, index, true);
            }
            break;
        case BatchShape::HELD_ONLY:
            appendHeldPair(buffer, index);
            break;
        case BatchShape::RECORDS_AND_HELD:
            appendPairRecord(buffer, index, true);
            appendPairRecord(buffer, index, false);
            appendHeldPair(buffer, count / 2 + index);
            break;
        }
    }
    return shape == BatchShape::RECORDS_AND_HELD ? count + count / 2 : count;
}

class LuaCollisionBindingsPairCapacityTest : public LuaCollisionBindingsTest {
  protected:
    LuaCollisionBindingsPairCapacityTest()
        : m_dispatchId{IRSystem::findSystem(IRSystem::DISPATCH_LUA_OVERLAP)}
        , m_dispatch{*IRSystem::getSystemParams<OverlapSystem>(m_dispatchId)}
        , m_buffer{IREntity::singleton<C_ContactBuffer>()} {
        // The profiler registers a call site on its first run. An empty,
        // unchanged batch runs those of both hooks and leaves both pair lists
        // unallocated.
        runSetupHook(m_dispatch);
        m_dispatch.tick(m_buffer);
    }

    std::size_t rowCallAllocations() {
        const IRTest::AllocationCounter counter;
        m_dispatch.tick(m_buffer);
        return counter.allocations();
    }

    IRSystem::SystemId m_dispatchId;
    OverlapSystem &m_dispatch;
    C_ContactBuffer &m_buffer;
};

class LuaCollisionBindingsPairShapeTest : public LuaCollisionBindingsPairCapacityTest,
                                          public testing::WithParamInterface<BatchShape> {};

TEST_P(LuaCollisionBindingsPairShapeTest, RowCallNeverGrowsThePairLists) {
    sol::state &lua = m_lua.lua();
    lua.script("enters = 0 exits = 0");
    const bool handlers = GetParam() == BatchShape::TWO_SIDED_WITH_HANDLERS;
    if (handlers) {
        lua.script(R"lua(
            IRCollision.onOverlapEnter(PROJECTILE, ENEMY, function(a, b) enters = enters + 1 end)
            IRCollision.onOverlapExit(PROJECTILE, ENEMY, function(a, b) exits = exits + 1 end)
        )lua");
    }

    std::size_t allocations = 0;
    for (const std::size_t count : {1u, 8u, 64u, 512u, 1u, 512u}) {
        // The lists swap every update, so a rise reaches both only by the second.
        for (int update = 0; update < 3; ++update) {
            const std::size_t uniquePairs = fillBatch(m_buffer, GetParam(), count);
            runSetupHook(m_dispatch);
            allocations += rowCallAllocations();
            ASSERT_EQ(m_dispatch.previousPairs_.size(), uniquePairs) << count << " pairs";
        }
    }
    EXPECT_EQ(allocations, 0u);
    EXPECT_EQ(lua["enters"].get<int>(), handlers ? 512 + 511 : 0);
    EXPECT_EQ(lua["exits"].get<int>(), handlers ? 511 : 0);
}

INSTANTIATE_TEST_SUITE_P(
    Shapes,
    LuaCollisionBindingsPairShapeTest,
    testing::Values(
        BatchShape::TWO_SIDED,
        BatchShape::ONE_SIDED,
        BatchShape::TRIPLICATE,
        BatchShape::HELD_ONLY,
        BatchShape::RECORDS_AND_HELD,
        BatchShape::TWO_SIDED_WITH_HANDLERS
    ),
    [](const testing::TestParamInfo<BatchShape> &info) -> std::string {
        switch (info.param) {
        case BatchShape::TWO_SIDED:
            return "TwoSided";
        case BatchShape::ONE_SIDED:
            return "OneSided";
        case BatchShape::TRIPLICATE:
            return "Triplicate";
        case BatchShape::HELD_ONLY:
            return "HeldOnly";
        case BatchShape::RECORDS_AND_HELD:
            return "RecordsAndHeld";
        case BatchShape::TWO_SIDED_WITH_HANDLERS:
            return "TwoSidedWithHandlers";
        }
        return "Unknown";
    }
);

// One more pair per update makes exact sizing grow on every update. Doubling
// keeps the growths logarithmic in the peak.
TEST_F(LuaCollisionBindingsPairCapacityTest, SlowRampGrowsLogarithmicallyInSetupOnly) {
    constexpr std::size_t kPeakPairs = 1000;
    // Each of the two lists doubles from 1 past the peak in 11 growths.
    constexpr std::size_t kMaxGrowths = 2 * 11;
    std::size_t setupAllocations = 0;
    std::size_t rowAllocations = 0;
    for (std::size_t count = 1; count <= kPeakPairs; ++count) {
        fillBatch(m_buffer, BatchShape::ONE_SIDED, count);
        {
            const IRTest::AllocationCounter counter;
            runSetupHook(m_dispatch);
            setupAllocations += counter.allocations();
        }
        rowAllocations += rowCallAllocations();
        ASSERT_EQ(m_dispatch.previousPairs_.size(), count);
    }
    RecordProperty("setupAllocations", static_cast<int>(setupAllocations));
    RecordProperty("rowAllocations", static_cast<int>(rowAllocations));
    EXPECT_EQ(rowAllocations, 0u);
    EXPECT_GT(setupAllocations, 0u);
    EXPECT_LE(setupAllocations, kMaxGrowths);
}

// The second dispatch prepares the other list of the swap and the fourth is
// warm, so one growth is all that may separate them.
TEST_F(LuaCollisionBindingsPairCapacityTest, SchedulerPreparesEachListInOneGrowth) {
    constexpr std::size_t kPairs = 512;
    fillBatch(m_buffer, BatchShape::TWO_SIDED, kPairs);
    std::array<std::size_t, 4> allocations{};
    for (std::size_t &dispatchAllocations : allocations) {
        const IRTest::AllocationCounter counter;
        m_system_manager.executeSystem(m_dispatchId);
        dispatchAllocations = counter.allocations();
        ASSERT_EQ(m_dispatch.previousPairs_.size(), kPairs);
    }
    RecordProperty("secondDispatch", static_cast<int>(allocations[1]));
    RecordProperty("fourthDispatch", static_cast<int>(allocations[3]));
    EXPECT_LE(allocations[1], allocations[3] + 1);
}

// The callback contract, derived without the system's merge: sorted unique
// pairs, every enter before every exit, arguments in the handler's layer order.
TEST_F(LuaCollisionBindingsPairCapacityTest, RandomBatchesMatchTheReferenceCallbackLog) {
    constexpr std::uint32_t kSeed = 7075;
    constexpr int kUpdates = 2000;
    constexpr std::uint32_t kEntities = 24;
    struct Edge {
        bool enter_;
        int handler_;
        EntityId first_;
        EntityId second_;
        bool operator==(const Edge &) const = default;
    };
    struct LayerOrder {
        std::uint32_t first_;
        std::uint32_t second_;
    };
    // Both orders of one layer pair, another pair, and a same-layer pair. The
    // batches also hold layer pairs that no handler names.
    constexpr std::array<LayerOrder, 4> kHandlers{{
        {kProjectile, kEnemy},
        {kEnemy, kProjectile},
        {kPlayer, kPickup},
        {kEnemy, kEnemy},
    }};
    const auto layerOf = [](EntityId entity) { return kProjectile << (entity * 7 % 4); };

    std::vector<Edge> actual;
    sol::state &lua = m_lua.lua();
    lua.set_function("recordEdge", [&actual](bool enter, int handler, EntityId a, EntityId b) {
        actual.push_back(Edge{enter, handler, a, b});
    });
    for (std::size_t handler = 0; handler < kHandlers.size(); ++handler) {
        lua["handler"] = handler;
        lua["layerA"] = kHandlers[handler].first_;
        lua["layerB"] = kHandlers[handler].second_;
        lua.script(R"lua(
            local id = handler
            IRCollision.onOverlapEnter(layerA, layerB, function(a, b) recordEdge(true, id, a, b) end)
            IRCollision.onOverlapExit(layerA, layerB, function(a, b) recordEdge(false, id, a, b) end)
        )lua");
    }

    using PairSet = std::set<std::pair<EntityId, EntityId>>;
    std::vector<Edge> expected;
    const auto expectEdges = [&](bool enter, const PairSet &pairs, const PairSet &others) {
        for (const auto &[lower, higher] : pairs) {
            if (others.contains({lower, higher})) {
                continue;
            }
            for (std::size_t handler = 0; handler < kHandlers.size(); ++handler) {
                const auto [first, second] = kHandlers[handler];
                const int id = static_cast<int>(handler);
                if (layerOf(lower) == first && layerOf(higher) == second) {
                    expected.push_back(Edge{enter, id, lower, higher});
                } else if (layerOf(higher) == first && layerOf(lower) == second) {
                    expected.push_back(Edge{enter, id, higher, lower});
                }
            }
        }
    };

    std::mt19937 rng(kSeed);
    const auto roll = [&rng](std::uint32_t bound) {
        return static_cast<std::uint32_t>(rng() % bound);
    };
    const auto randomPair = [&roll]() {
        const std::uint32_t lower = 1 + roll(kEntities - 1);
        const std::uint32_t higher = lower + 1 + roll(kEntities - lower);
        return std::pair<EntityId, EntityId>{lower, higher};
    };
    PairSet previous;
    int quietUpdates = 0;
    std::size_t callbacks = 0;
    for (int update = 0; update < kUpdates; ++update) {
        const bool hadRecords = !m_buffer.records_.empty();
        const bool heldChanges = roll(2) == 0;
        m_buffer.records_.clear();
        if (heldChanges) {
            m_buffer.heldPairs_.clear();
            for (std::uint32_t held = roll(12); held > 0; --held) {
                const auto [lower, higher] = randomPair();
                m_buffer.heldPairs_.push_back({lower, higher, layerOf(lower), layerOf(higher)});
            }
        }
        for (std::uint32_t contact = roll(3) == 0 ? 0 : 1 + roll(40); contact > 0; --contact) {
            const auto [lower, higher] = randomPair();
            const auto fromLower = contactBetween(lower, higher, layerOf(lower), layerOf(higher));
            const auto fromHigher = contactBetween(higher, lower, layerOf(higher), layerOf(lower));
            const std::uint32_t form = roll(4);
            m_buffer.records_.push_back(form == 1 ? fromHigher : fromLower);
            if (form >= 2) {
                m_buffer.records_.push_back(form == 2 ? fromHigher : fromLower);
            }
            if (heldChanges && roll(8) == 0) {
                m_buffer.heldPairs_.push_back({lower, higher, layerOf(lower), layerOf(higher)});
            }
        }
        m_buffer.heldPairsChanged_ = heldChanges || hadRecords;
        if (m_buffer.records_.empty() && !m_buffer.heldPairsChanged_) {
            ++quietUpdates;
        }

        PairSet current;
        for (const IRComponents::ContactRecord &record : m_buffer.records_) {
            current.insert(std::minmax(record.self_, record.other_));
        }
        for (const IRComponents::HeldContactPair &held : m_buffer.heldPairs_) {
            current.insert({held.a_, held.b_});
        }
        expected.clear();
        expectEdges(true, current, previous);
        expectEdges(false, previous, current);

        actual.clear();
        m_system_manager.executeSystem(m_dispatchId);
        ASSERT_TRUE(actual == expected) << "seed " << kSeed << ", update " << update;
        callbacks += actual.size();
        previous = std::move(current);
    }
    RecordProperty("seed", static_cast<int>(kSeed));
    RecordProperty("updates", kUpdates);
    RecordProperty("quietUpdates", quietUpdates);
    RecordProperty("callbacks", static_cast<int>(callbacks));
    EXPECT_GT(quietUpdates, 50);
    EXPECT_GT(callbacks, 10000u);
}

// Registering a handler before the dispatch system exists raises a clear
// Lua-visible error rather than silently dropping it.

TEST(LuaCollisionBindingsUnregisteredTest, OnOverlapEnterRaisesWithoutDispatchSystem) {
    IRScript::LuaScript lua;
    IREntity::EntityManager entityManager;
    IRSystem::SystemManager systemManager;
    lua.bindLuaDrivenEcs(); // binds IRCollision, but no prefab system registered

    auto result = lua.lua().safe_script(
        "IRCollision.onOverlapEnter(1, 2, function(a, b) end)",
        sol::script_pass_on_error
    );
    EXPECT_FALSE(result.valid());
}

} // namespace
