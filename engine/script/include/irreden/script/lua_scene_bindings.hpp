#ifndef LUA_SCENE_BINDINGS_H
#define LUA_SCENE_BINDINGS_H

#include <irreden/ir_entity.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/script/component_scene_apply_never.hpp>
#include <irreden/script/lua_script.hpp>

#include <sol/sol.hpp>

#include <list>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace IRScript::detail {

struct SceneStateDefinition {
    std::list<IRSystem::SystemId> update_;
    std::list<IRSystem::SystemId> render_;
    sol::protected_function enter_;
    sol::protected_function exit_;
    sol::protected_function teardown_;
    bool resetWorld_ = false;
};

struct SceneMachineDefinition {
    std::unordered_map<int, std::string> names_;
    std::unordered_map<int, SceneStateDefinition> states_;
    std::unordered_map<int, std::unordered_set<int>> transitions_;
    sol::protected_function onTransition_;
    bool hasTransitions_ = false;
};

inline const char *sceneEventName(IRTime::Events event) {
    switch (event) {
    case IRTime::UPDATE:
        return "UPDATE";
    case IRTime::RENDER:
        return "RENDER";
    case IRTime::INPUT:
        return "INPUT";
    case IRTime::START:
        return "START";
    case IRTime::END:
        return "END";
    }
    return "UNKNOWN";
}

inline int requireSceneInteger(const sol::object &value, const std::string &where) {
    if (value.get_type() != sol::type::number) {
        throw sol::error{where + ": expected a state value from the states enum table"};
    }
    const double number = value.as<double>();
    if (number != IRMath::floor(number) || number < 0.0 ||
        number > static_cast<double>(std::numeric_limits<int>::max())) {
        throw sol::error{where + ": expected a non-negative integer state value"};
    }
    return static_cast<int>(number);
}

inline int requireSceneMember(
    const sol::object &value,
    const std::unordered_map<int, std::string> &names,
    const std::string &where
) {
    const int state = requireSceneInteger(value, where);
    if (!names.contains(state)) {
        throw sol::error{where + ": value " + std::to_string(state) + " is not in the states enum"};
    }
    return state;
}

inline sol::protected_function
optionalSceneFunction(const sol::table &table, const char *field, const std::string &where) {
    sol::object value = table[field];
    if (!value.valid() || value.get_type() == sol::type::lua_nil) {
        return {};
    }
    if (value.get_type() != sol::type::function) {
        throw sol::error{where + ": field '" + field + "' must be a function"};
    }
    return value.as<sol::protected_function>();
}

inline std::list<IRSystem::SystemId> requireSceneSystemList(
    const sol::object &value,
    const char *field,
    IRSystem::SystemId sceneApply,
    std::unordered_set<IRSystem::SystemId> &seen
) {
    if (value.get_type() != sol::type::table) {
        throw sol::error{std::string("IRScene.define: field '") + field + "' must be a flat table"};
    }
    const sol::table table = value.as<sol::table>();
    const std::size_t size = table.size();
    std::size_t entries = 0;
    for (const auto &entry : table) {
        ++entries;
        const int index = requireSceneInteger(
            entry.first,
            std::string("IRScene.define ") + field + " list index"
        );
        if (index < 1 || static_cast<std::size_t>(index) > size) {
            throw sol::error{
                std::string("IRScene.define: field '") + field + "' must be a dense array"
            };
        }
    }
    if (entries != size) {
        throw sol::error{
            std::string("IRScene.define: field '") + field + "' must be a dense array"
        };
    }

    std::list<IRSystem::SystemId> systems;
    const IRSystem::SystemId systemCount = IRSystem::getSystemManager().getSystemCount();
    for (std::size_t i = 1; i <= size; ++i) {
        sol::object item = table[i];
        const int raw =
            requireSceneInteger(item, std::string("IRScene.define ") + field + " system id");
        const auto system = static_cast<IRSystem::SystemId>(raw);
        if (system >= systemCount) {
            throw sol::error{
                "IRScene.define: system id " + std::to_string(raw) + " is not registered"
            };
        }
        if (system == sceneApply) {
            throw sol::error{"IRScene.define: SCENE_APPLY cannot appear in a state pipeline"};
        }
        if (!seen.insert(system).second) {
            throw sol::error{
                "IRScene.define: system id " + std::to_string(raw) +
                " appears more than once in the state's UPDATE and RENDER lists"
            };
        }
        systems.push_back(system);
    }
    return systems;
}

inline SceneMachineDefinition
parseSceneDefinition(const sol::table &options, IRSystem::SystemId sceneApply) {
    SceneMachineDefinition built;
    sol::object statesObject = options["states"];
    if (statesObject.get_type() != sol::type::table) {
        throw sol::error{"IRScene.define: 'states' must be an IREnum table"};
    }
    for (const auto &entry : statesObject.as<sol::table>()) {
        if (entry.first.get_type() != sol::type::string) {
            throw sol::error{"IRScene.define: every states key must be a string name"};
        }
        const int state = requireSceneInteger(entry.second, "IRScene.define states");
        if (!built.names_.emplace(state, entry.first.as<std::string>()).second) {
            throw sol::error{"IRScene.define: states enum values must be unique"};
        }
    }
    if (built.names_.empty()) {
        throw sol::error{"IRScene.define: states enum must not be empty"};
    }

    sol::object defsObject = options["defs"];
    if (defsObject.get_type() != sol::type::table) {
        throw sol::error{"IRScene.define: 'defs' must be a table"};
    }
    const sol::table defs = defsObject.as<sol::table>();
    for (const auto &entry : defs) {
        requireSceneMember(entry.first, built.names_, "IRScene.define defs key");
    }
    for (const auto &[state, name] : built.names_) {
        sol::object definitionObject = defs[state];
        if (definitionObject.get_type() != sol::type::table) {
            throw sol::error{"IRScene.define: missing definition for state " + name};
        }
        const sol::table definition = definitionObject.as<sol::table>();
        std::unordered_set<IRSystem::SystemId> seen;
        SceneStateDefinition parsed;
        parsed.update_ = requireSceneSystemList(definition["update"], "update", sceneApply, seen);
        parsed.render_ = requireSceneSystemList(definition["render"], "render", sceneApply, seen);
        parsed.enter_ = optionalSceneFunction(definition, "enter", "IRScene.define " + name);
        parsed.exit_ = optionalSceneFunction(definition, "exit", "IRScene.define " + name);
        parsed.teardown_ = optionalSceneFunction(definition, "teardown", "IRScene.define " + name);
        sol::object reset = definition["resetWorld"];
        if (reset.valid() && reset.get_type() != sol::type::lua_nil) {
            if (reset.get_type() != sol::type::boolean) {
                throw sol::error{"IRScene.define " + name + ": resetWorld must be boolean"};
            }
            parsed.resetWorld_ = reset.as<bool>();
        }
        built.states_.emplace(state, std::move(parsed));
    }

    sol::object transitionsObject = options["transitions"];
    if (transitionsObject.valid() && transitionsObject.get_type() != sol::type::lua_nil) {
        if (transitionsObject.get_type() != sol::type::table) {
            throw sol::error{"IRScene.define: 'transitions' must be a table"};
        }
        built.hasTransitions_ = true;
        for (const auto &entry : transitionsObject.as<sol::table>()) {
            const int from =
                requireSceneMember(entry.first, built.names_, "IRScene.define transitions key");
            if (entry.second.get_type() != sol::type::table) {
                throw sol::error{"IRScene.define: every transition row must be a table"};
            }
            auto &targets = built.transitions_[from];
            for (const auto &target : entry.second.as<sol::table>()) {
                targets.insert(requireSceneMember(
                    target.second,
                    built.names_,
                    "IRScene.define transition target"
                ));
            }
        }
    }
    built.onTransition_ = optionalSceneFunction(options, "onTransition", "IRScene.define");
    return built;
}

} // namespace IRScript::detail

namespace IRSystem {

template <> struct System<SCENE_APPLY> {
    void tick(IRComponents::C_SceneApplyNever &) {}

    void beginTick() {
        const auto event = getSystemManager().executingEvent();
        if (!event || *event != IRTime::INPUT) {
            IRE_LOG_ERROR("SCENE_APPLY must run from the INPUT pipeline");
            return;
        }
        applyPending();
    }

    static SystemId create() {
        return registerSystem<SCENE_APPLY, IRComponents::C_SceneApplyNever, MainThread>(
            "SceneApply"
        );
    }

    void define(IRScript::detail::SceneMachineDefinition definition) {
        if (m_defined) {
            throw sol::error{"IRScene.define may only be called once"};
        }
        m_definition = std::move(definition);
        m_defined = true;
    }

    void request(int state) {
        requireDefined("IRScene.request");
        if (!m_definition.names_.contains(state)) {
            throw sol::error{
                "IRScene.request: value " + std::to_string(state) + " is not in the states enum"
            };
        }
        const std::optional<int> from = m_applyingTarget ? m_applyingTarget : m_current;
        if (m_definition.hasTransitions_ && from) {
            const auto row = m_definition.transitions_.find(*from);
            if (row == m_definition.transitions_.end() || !row->second.contains(state)) {
                throw sol::error{
                    "IRScene.request: transition " + m_definition.names_.at(*from) + " -> " +
                    m_definition.names_.at(state) + " is not declared"
                };
            }
        }
        m_pending = state;
    }

    bool applyFromLua() {
        requireDefined("IRScene.apply");
        if (m_applyingTarget) {
            throw sol::error{
                "IRScene.apply cannot run from a transition hook; request instead, and "
                "SCENE_APPLY applies it next INPUT"
            };
        }
        const auto event = getSystemManager().executingEvent();
        if (event) {
            if (*event == IRTime::INPUT) {
                throw sol::error{
                    "IRScene.apply cannot run from INPUT; request the transition and let "
                    "SCENE_APPLY apply it"
                };
            }
            throw sol::error{
                std::string("IRScene.apply cannot replace the executing ") +
                IRScript::detail::sceneEventName(*event) + " pipeline"
            };
        }
        return applyPending();
    }

    std::optional<int> current() const {
        return m_current;
    }

    std::optional<std::string> currentName() const {
        if (!m_current) {
            return std::nullopt;
        }
        return m_definition.names_.at(*m_current);
    }

    std::uint64_t transitionCount() const {
        return m_transitionCount;
    }

  private:
    class ApplyingTargetScope {
      public:
        ApplyingTargetScope(std::optional<int> &target, int value)
            : m_target(target) {
            m_target = value;
        }

        ~ApplyingTargetScope() {
            m_target.reset();
        }

      private:
        std::optional<int> &m_target;
    };

    void requireDefined(const char *caller) const {
        if (!m_defined) {
            throw sol::error{std::string(caller) + ": call IRScene.define first"};
        }
    }

    void callHook(
        sol::protected_function &hook, const char *name, int owner, std::optional<int> argument
    ) {
        if (!hook.valid()) {
            return;
        }
        sol::protected_function_result result = argument ? hook(*argument) : hook(sol::lua_nil);
        if (!result.valid()) {
            sol::error error = result;
            IRE_LOG_ERROR(
                "IRScene state '{}' {} hook error: {}",
                m_definition.names_.at(owner),
                name,
                error.what()
            );
        }
    }

    bool applyPending() {
        requireDefined("IRScene.apply");
        if (!m_pending) {
            return false;
        }
        const int target = *m_pending;
        m_pending.reset();
        ApplyingTargetScope applyingTarget{m_applyingTarget, target};
        const std::optional<int> from = m_current;
        if (from) {
            callHook(m_definition.states_.at(*from).exit_, "exit", *from, target);
        }
        auto &next = m_definition.states_.at(target);
        if (next.resetWorld_) {
            if (from) {
                callHook(m_definition.states_.at(*from).teardown_, "teardown", *from, target);
            }
            IREntity::resetGameplay();
        }
        registerPipeline(IRTime::UPDATE, next.update_);
        registerPipeline(IRTime::RENDER, next.render_);
        callHook(next.enter_, "enter", target, from);
        m_current = target;
        ++m_transitionCount;
        if (m_definition.onTransition_.valid()) {
            sol::protected_function_result result =
                from ? m_definition.onTransition_(*from, target)
                     : m_definition.onTransition_(sol::lua_nil, target);
            if (!result.valid()) {
                sol::error error = result;
                IRE_LOG_ERROR("IRScene onTransition hook error: {}", error.what());
            }
        }
        return true;
    }

    IRScript::detail::SceneMachineDefinition m_definition;
    std::optional<int> m_current;
    std::optional<int> m_pending;
    std::optional<int> m_applyingTarget;
    std::uint64_t m_transitionCount = 0;
    bool m_defined = false;
};

} // namespace IRSystem

namespace IRScript::detail {

inline void bindScene(LuaScript &script) {
    sol::state &lua = script.lua();
    sol::object existing = lua["IRScene"];
    if (existing.valid() && existing.get_type() != sol::type::lua_nil &&
        existing.get_type() != sol::type::table) {
        throw std::invalid_argument("IRScene must be a table before bindLuaScene()");
    }
    sol::table scene =
        existing.get_type() == sol::type::table ? existing.as<sol::table>() : lua.create_table();
    const IRSystem::SystemId id = script.registerPrefabSystem<IRSystem::SCENE_APPLY>();
    auto *machine =
        IRSystem::getSystemManager().getSystemParams<IRSystem::System<IRSystem::SCENE_APPLY>>(id);

    scene["define"] = [machine, id](sol::table options) {
        machine->define(parseSceneDefinition(options, id));
    };
    scene["request"] = [machine](sol::object state) {
        machine->request(requireSceneInteger(state, "IRScene.request"));
    };
    scene["apply"] = [machine]() { return machine->applyFromLua(); };
    scene["current"] = [machine]() -> sol::optional<lua_Integer> {
        const auto current = machine->current();
        return current ? sol::optional<lua_Integer>{*current} : sol::nullopt;
    };
    scene["currentName"] = [machine]() -> sol::optional<std::string> {
        const auto name = machine->currentName();
        return name ? sol::optional<std::string>{*name} : sol::nullopt;
    };
    scene["transitionCount"] = [machine]() {
        return static_cast<lua_Integer>(machine->transitionCount());
    };
    lua["IRScene"] = scene;
}

} // namespace IRScript::detail

#endif /* LUA_SCENE_BINDINGS_H */
