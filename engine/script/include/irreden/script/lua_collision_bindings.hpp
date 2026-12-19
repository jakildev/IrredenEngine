#ifndef LUA_COLLISION_BINDINGS_H
#define LUA_COLLISION_BINDINGS_H

// IRCollision Lua bindings — register Lua handlers that fire on
// AABB overlap enter / exit between two collision-layer-tagged entities.
//
//   IRCollision.onOverlapEnter(layerA, layerB, function(entA, entB) ... end)
//   IRCollision.onOverlapExit (layerA, layerB, function(entA, entB) ... end)
//
// Handlers are keyed by the (unordered) layer pair and stored in
// DISPATCH_LUA_OVERLAP's session-lifetime state (NOT in a component) —
// the binding reaches that system through the LuaScript's prefab-system-id map
// (`IRSystem.systemId`'s mechanism), so a creation must
// `registerPrefabSystem<IRSystem::DISPATCH_LUA_OVERLAP>()` and put the
// system in its UPDATE pipeline before registering handlers.
//
// The dispatcher passes the entity on `layerA` as the callback's FIRST arg and
// the entity on `layerB` as the second (D4 arg-ordering), so a creation can
// dispatch on the source entity's kind without re-checking layers in Lua. No
// physics response — overlap notification only.
//
// `IRCollision.Layer.*` mirrors the engine's `CollisionLayerMask` enum as an
// integer table (cpp-lua-enums.md). Raw integer layer bits beyond the named
// engine layers are also accepted — the dispatcher keys on the value, not the
// name — so gameplay layers (player / enemy / projectile / pickup) can be
// plain bit constants a creation defines.

#define SOL_ALL_SAFETIES_ON 1
#include <sol/sol.hpp>

#include <irreden/ir_system.hpp>
#include <irreden/script/ir_script_utils.hpp>
#include <irreden/script/lua_script.hpp>

#include <irreden/update/components/component_collision_layer.hpp>
#include <irreden/update/components/component_contact_buffer.hpp>
#include <irreden/update/components/component_contact_event.hpp>
#include <irreden/update/collider_index.hpp>
#include <irreden/update/systems/system_dispatch_lua_overlap.hpp>

#include <cstddef>
#include <cstdint>
#include <string>

namespace IRScript::detail {

// Resolve the live DISPATCH_LUA_OVERLAP instance via the SystemManager
// registry, raising a Lua-visible error that points at the missing
// registration call (mirrors `IRSystem.systemId`'s fail-fast diagnostic).
inline IRSystem::System<IRSystem::DISPATCH_LUA_OVERLAP> *resolveOverlapDispatch() {
    const IRSystem::SystemId id = IRSystem::findSystem(IRSystem::DISPATCH_LUA_OVERLAP);
    if (id == IRSystem::kNullSystemId) {
        throw sol::error{"IRCollision.onOverlap*: DISPATCH_LUA_OVERLAP is not registered "
                         "— the C++ creation must call "
                         "LuaScript::registerPrefabSystem<IRSystem::DISPATCH_LUA_OVERLAP>() "
                         "and add it to the UPDATE pipeline before main.lua registers handlers"};
    }
    auto *system = IRSystem::getSystemParams<IRSystem::System<IRSystem::DISPATCH_LUA_OVERLAP>>(id);
    if (system == nullptr) {
        throw sol::error{"IRCollision.onOverlap*: overlap dispatch system params are null"};
    }
    return system;
}

inline void bindCollisionEvents(LuaScript &script) {
    sol::state &lua = script.lua();
    // The closures resolve the dispatch system at call time, by which point
    // the creation has registered it.

    if (!lua["IRCollision"].valid()) {
        lua["IRCollision"] = lua.create_table();
    }
    sol::table collision = lua["IRCollision"];

    if (!collision["Layer"].valid()) {
        sol::table layer = lua.create_table();
#define IR_BIND_COLLISION_LAYER(name)                                                              \
    layer[#name] = static_cast<lua_Integer>(IRComponents::CollisionLayerMask::name)
        IR_BIND_COLLISION_LAYER(COLLISION_LAYER_DEFAULT);
        IR_BIND_COLLISION_LAYER(COLLISION_LAYER_NOTE_BLOCK);
        IR_BIND_COLLISION_LAYER(COLLISION_LAYER_NOTE_PLATFORM);
        IR_BIND_COLLISION_LAYER(COLLISION_LAYER_PARTICLE);
#undef IR_BIND_COLLISION_LAYER
        collision["Layer"] = layer;
    }

    collision["contacts"] =
        statefulLuaFunction([&script](const IRComponents::C_ContactEvent &event) -> sol::table {
            sol::state_view state{script.lua().lua_state()};
            const auto *buffer = IREntity::singletonOrNull<IRComponents::C_ContactBuffer>();
            if (buffer == nullptr || event.tick_ != buffer->tick_ ||
                event.first_ > buffer->records_.size() ||
                event.count_ > buffer->records_.size() - event.first_) {
                return state.create_table();
            }

            sol::table result = state.create_table(static_cast<int>(event.count_), 0);
            for (std::size_t i = 0; i < event.count_; ++i) {
                const IRComponents::ContactRecord &contact = buffer->records_[event.first_ + i];
                sol::table record = state.create_table(0, 5);
                record["other"] = static_cast<lua_Integer>(contact.other_);
                record["time"] = contact.time_;
                record["axis"] = contact.axis_;
                record["sign"] = contact.sign_;
                record["layer"] = static_cast<lua_Integer>(contact.otherLayer_);
                result[static_cast<lua_Integer>(i + 1)] = record;
            }
            return result;
        });

    collision["wake"] = [](lua_Integer entity) {
        IRPrefab::Collision::wake(static_cast<IREntity::EntityId>(entity));
    };
    collision["isSleeping"] = [](lua_Integer entity) {
        return IRPrefab::Collision::isSleeping(static_cast<IREntity::EntityId>(entity));
    };

    collision["onOverlapEnter"] =
        [](lua_Integer layerA, lua_Integer layerB, sol::protected_function fn) {
            resolveOverlapDispatch()->registerEnterHandler(
                static_cast<std::uint32_t>(layerA),
                static_cast<std::uint32_t>(layerB),
                std::move(fn)
            );
        };
    collision["onOverlapExit"] =
        [](lua_Integer layerA, lua_Integer layerB, sol::protected_function fn) {
            resolveOverlapDispatch()->registerExitHandler(
                static_cast<std::uint32_t>(layerA),
                static_cast<std::uint32_t>(layerB),
                std::move(fn)
            );
        };
}

} // namespace IRScript::detail

#endif /* LUA_COLLISION_BINDINGS_H */
