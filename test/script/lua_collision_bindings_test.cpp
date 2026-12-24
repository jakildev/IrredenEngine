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
#include <irreden/update/systems/system_collision_event_clear.hpp>
#include <irreden/update/systems/system_collision_note_platform.hpp>
#include <irreden/update/systems/system_collision_response.hpp>
#include <irreden/update/systems/system_dispatch_lua_overlap.hpp>
#include <irreden/update/systems/system_propagate_transform.hpp>
#include <irreden/update/systems/system_velocity.hpp>

#include <sol/sol.hpp>

#include <cstdint>
#include <string>
#include <utility>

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
        // Registering COLLISION_NOTE_PLATFORM creates the shared overlap
        // contact batch (C_OverlapContactBatch); registering the dispatch
        // system makes its params reachable from the IRCollision binding.
        m_lua.registerPrefabSystems<
            IRSystem::COLLISION_EVENT_CLEAR,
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
                IRSystem.systemId(IRSystem.SystemName.COLLISION_EVENT_CLEAR),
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
