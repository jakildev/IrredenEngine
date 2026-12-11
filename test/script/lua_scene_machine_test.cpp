#include <gtest/gtest.h>

#include <irreden/ir_entity.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/script/lua_script.hpp>

#include <irreden/common/components/component_persistent.hpp>

#include <array>
#include <functional>
#include <string>
#include <vector>

namespace {

struct C_SceneTestNever {};
struct C_SceneTestSingleton {};
struct C_SceneTestGameplay {};

class LuaSceneMachineTest : public testing::Test {
  protected:
    LuaSceneMachineTest() {
        m_lua.bindLuaDrivenEcs();
        m_lua.bindLuaScene();
        m_sceneApply = IRSystem::findSystem(IRSystem::SCENE_APPLY);
        m_systemManager.registerPipeline(IRTime::INPUT, {m_sceneApply});
    }

    IRSystem::SystemId makePassSystem(int &counter, std::function<void()> action = {}) {
        return IRSystem::createSystem<C_SceneTestNever>(
            "SceneTestPass",
            [](C_SceneTestNever &) {},
            [&counter, action = std::move(action)]() {
                ++counter;
                if (action) {
                    action();
                }
            }
        );
    }

    void setId(const char *name, IRSystem::SystemId id) {
        m_lua.lua()[name] = static_cast<lua_Integer>(id);
    }

    void runScript(const std::string &source) {
        const auto result = m_lua.lua().safe_script(source, sol::script_pass_on_error);
        ASSERT_TRUE(result.valid()) << sol::error(result).what();
    }

    IRScript::LuaScript m_lua;
    IREntity::EntityManager m_entityManager;
    IRSystem::SystemManager m_systemManager;
    IRSystem::SystemId m_sceneApply = IRSystem::kNullSystemId;
};

TEST_F(LuaSceneMachineTest, RequestInUpdateSwapsOnlyFutureUpdateAndRenderPasses) {
    std::array<int, 5> ticks{};
    bool requestValid = false;
    const auto request = makePassSystem(ticks[0], [this, &requestValid]() {
        const auto result =
            m_lua.lua().safe_script("IRScene.request(Scene.PLAY)", sol::script_pass_on_error);
        requestValid = result.valid();
    });
    const auto titleUpdate = makePassSystem(ticks[1]);
    const auto titleRender = makePassSystem(ticks[2]);
    const auto playUpdate = makePassSystem(ticks[3]);
    const auto playRender = makePassSystem(ticks[4]);
    setId("requestId", request);
    setId("titleUpdateId", titleUpdate);
    setId("titleRenderId", titleRender);
    setId("playUpdateId", playUpdate);
    setId("playRenderId", playRender);
    runScript(R"lua(
        Scene = IREnum.register("SceneSwap", { "TITLE", "PLAY", "PAUSE" })
        IRScene.define {
            states = Scene,
            defs = {
                [Scene.TITLE] = { update = { requestId, titleUpdateId }, render = { titleRenderId } },
                [Scene.PLAY] = { update = { playUpdateId }, render = { playRenderId } },
                [Scene.PAUSE] = { update = {}, render = {} },
            },
            transitions = { [Scene.TITLE] = { Scene.PLAY }, [Scene.PLAY] = { Scene.PAUSE } },
        }
        IRScene.request(Scene.TITLE)
    )lua");

    const auto systemsBefore = m_systemManager.getSystemCount();
    m_systemManager.executePipeline(IRTime::INPUT);
    m_systemManager.executePipeline(IRTime::UPDATE);
    m_systemManager.executePipeline(IRTime::RENDER);
    EXPECT_TRUE(requestValid);
    EXPECT_EQ(ticks, (std::array<int, 5>{1, 1, 1, 0, 0}));

    m_systemManager.executePipeline(IRTime::INPUT);
    m_systemManager.executePipeline(IRTime::UPDATE);
    m_systemManager.executePipeline(IRTime::RENDER);
    EXPECT_EQ(ticks, (std::array<int, 5>{1, 1, 1, 1, 1}));
    EXPECT_EQ(m_systemManager.getSystemCount(), systemsBefore);
    runScript(R"lua(
        assert(IRScene.current() == Scene.PLAY)
        assert(IRScene.currentName() == "PLAY")
        assert(IRScene.transitionCount() == 2)
    )lua");
}

TEST_F(LuaSceneMachineTest, SceneApplyCannotShareAParallelGroup) {
    int peerTicks = 0;
    const auto peer = makePassSystem(peerTicks);
    m_systemManager.registerPipelineGroups(IRTime::INPUT, {{m_sceneApply, peer}});

    EXPECT_THROW(m_systemManager.validateAllPipelineGroups(), std::runtime_error);
}

TEST_F(LuaSceneMachineTest, DefineRejectsInvalidDefinitionsAndASecondCall) {
    int ticks = 0;
    const auto peer = makePassSystem(ticks);
    setId("peerId", peer);
    setId("sceneApplyId", m_sceneApply);
    setId("unregisteredId", m_systemManager.getSystemCount());
    runScript(R"lua(
        Scene = IREnum.register("SceneValidation", { "ONLY" })

        local function rejects(update, render, expected)
            local ok, message = pcall(IRScene.define, {
                states = Scene,
                defs = { [Scene.ONLY] = { update = update, render = render } },
            })
            assert(not ok and string.find(message, expected, 1, true), message)
        end

        rejects({ peerId, peerId }, {}, "appears more than once")
        rejects({ [2] = peerId }, {}, "dense array")
        rejects({ unregisteredId }, {}, "not registered")
        rejects({ sceneApplyId }, {}, "SCENE_APPLY")

        IRScene.define {
            states = Scene,
            defs = { [Scene.ONLY] = { update = { peerId }, render = {} } },
        }
        local ok, message = pcall(IRScene.define, {
            states = Scene,
            defs = { [Scene.ONLY] = { update = {}, render = {} } },
        })
        assert(not ok and string.find(message, "only be called once", 1, true), message)
    )lua");
}

TEST_F(LuaSceneMachineTest, ResetHooksRunInOrderAndEnterRequestSurvivesForNextPass) {
    int titleTicks = 0;
    int playTicks = 0;
    int pauseTicks = 0;
    const auto title = makePassSystem(titleTicks);
    const auto play = makePassSystem(playTicks);
    const auto pause = makePassSystem(pauseTicks);
    setId("titleId", title);
    setId("playId", play);
    setId("pauseId", pause);

    IREntity::singleton<C_SceneTestSingleton>();
    IREntity::getComponentType<C_SceneTestGameplay>();
    const IREntity::EntityId persistent = IREntity::createEntity(IRComponents::C_Persistent{});
    const auto preserveCount = m_entityManager.getLiveEntityCount();
    constexpr int kGameplayCount = 3;
    for (int i = 0; i < kGameplayCount; ++i) {
        IREntity::createEntity(C_SceneTestGameplay{});
    }
    ASSERT_EQ(
        m_entityManager.getLiveEntityCount(),
        preserveCount + static_cast<IREntity::EntityId>(kGameplayCount)
    );
    m_lua.lua()["liveCount"] = [this]() { return m_entityManager.getLiveEntityCount(); };
    runScript(R"lua(
        Scene = IREnum.register("SceneHooks", { "TITLE", "PLAY", "PAUSE" })
        hookLog = {}
        local function note(value) table.insert(hookLog, value) end
        IRScene.define {
            states = Scene,
            defs = {
                [Scene.TITLE] = {
                    update = { titleId }, render = {},
                    exit = function() note("exit") end,
                    teardown = function() note("teardown") end,
                },
                [Scene.PLAY] = {
                    update = { playId }, render = {}, resetWorld = true,
                    enter = function()
                        note("enter:" .. tostring(liveCount()))
                        IRScene.request(Scene.PAUSE)
                    end,
                },
                [Scene.PAUSE] = { update = { pauseId }, render = {} },
            },
            transitions = {
                [Scene.TITLE] = { Scene.PLAY },
                [Scene.PLAY] = { Scene.PAUSE },
            },
            onTransition = function() note("observer") end,
        }
        IRScene.request(Scene.TITLE)
        assert(IRScene.apply())
        hookLog = {}
        IRScene.request(Scene.PLAY)
    )lua");

    m_systemManager.executePipeline(IRTime::INPUT);
    EXPECT_EQ(m_entityManager.getLiveEntityCount(), preserveCount);
    EXPECT_TRUE(IREntity::entityExists(persistent));
    const auto hookResult = m_lua.lua().safe_script(
        R"lua(
        return table.concat(hookLog, ",")
    )lua",
        sol::script_pass_on_error
    );
    ASSERT_TRUE(hookResult.valid());
    EXPECT_EQ(
        hookResult.get<std::string>(),
        "exit,teardown,enter:" + std::to_string(preserveCount) + ",observer"
    );

    m_systemManager.executePipeline(IRTime::INPUT);
    runScript("assert(IRScene.current() == Scene.PAUSE)");
}

TEST_F(LuaSceneMachineTest, ApplyFromHookRaisesAndLeavesTheOuterTransitionConsistent) {
    std::array<int, 2> ticks{};
    const auto stateB = makePassSystem(ticks[0]);
    const auto stateC = makePassSystem(ticks[1]);
    setId("stateBId", stateB);
    setId("stateCId", stateC);
    runScript(R"lua(
        Scene = IREnum.register("SceneHookApply", { "A", "B", "C" })
        transitions = {}
        IRScene.define {
            states = Scene,
            defs = {
                [Scene.A] = { update = {}, render = {} },
                [Scene.B] = {
                    update = { stateBId }, render = {},
                    enter = function()
                        IRScene.request(Scene.C)
                        hookApplyOk, hookApplyError = pcall(IRScene.apply)
                    end,
                },
                [Scene.C] = { update = { stateCId }, render = {} },
            },
            onTransition = function(from, to)
                table.insert(transitions, { from = from, to = to })
            end,
        }
        IRScene.request(Scene.B)
        assert(IRScene.apply())
        assert(not hookApplyOk and string.find(hookApplyError, "transition hook", 1, true))
        assert(IRScene.current() == Scene.B)
        assert(#transitions == 1 and transitions[1].from == nil and transitions[1].to == Scene.B)
    )lua");

    m_systemManager.executePipeline(IRTime::UPDATE);
    EXPECT_EQ(ticks, (std::array<int, 2>{1, 0}));

    runScript(R"lua(
        assert(IRScene.apply())
        assert(IRScene.current() == Scene.C)
        assert(#transitions == 2)
        assert(transitions[2].from == Scene.B and transitions[2].to == Scene.C)
    )lua");
    m_systemManager.executePipeline(IRTime::UPDATE);
    EXPECT_EQ(ticks, (std::array<int, 2>{1, 1}));
}

TEST_F(LuaSceneMachineTest, UndeclaredRequestIsRefusedAndLastRequestBeforeApplyWins) {
    std::array<int, 3> ticks{};
    const auto title = makePassSystem(ticks[0]);
    const auto play = makePassSystem(ticks[1]);
    const auto pause = makePassSystem(ticks[2]);
    setId("titleId", title);
    setId("playId", play);
    setId("pauseId", pause);
    runScript(R"lua(
        Scene = IREnum.register("SceneRefusal", { "TITLE", "PLAY", "PAUSE" })
        IRScene.define {
            states = Scene,
            defs = {
                [Scene.TITLE] = { update = { titleId }, render = {} },
                [Scene.PLAY] = { update = { playId }, render = {} },
                [Scene.PAUSE] = { update = { pauseId }, render = {} },
            },
            transitions = {
                [Scene.TITLE] = { Scene.PLAY },
                [Scene.PAUSE] = { Scene.TITLE },
            },
        }
        IRScene.request(Scene.TITLE)
        IRScene.request(Scene.PAUSE)
        assert(IRScene.apply())
        assert(IRScene.current() == Scene.PAUSE)
    )lua");
    m_systemManager.executePipeline(IRTime::UPDATE);
    EXPECT_EQ(ticks, (std::array<int, 3>{0, 0, 1}));

    runScript(R"lua(
        IRScene.request(Scene.TITLE)
        assert(IRScene.apply())
        local ok, message = pcall(IRScene.request, Scene.PAUSE)
        assert(not ok and string.find(message, "not declared"))
        assert(IRScene.current() == Scene.TITLE)
        assert(not IRScene.apply())
    )lua");
    m_systemManager.executePipeline(IRTime::UPDATE);
    EXPECT_EQ(ticks, (std::array<int, 3>{1, 0, 1}));
}

TEST_F(LuaSceneMachineTest, ApplyFromUpdateAndRenderRaisesWithoutChangingPipelines) {
    std::array<int, 4> ticks{};
    const auto updateApply = makePassSystem(ticks[0], [this]() {
        m_lua.lua().safe_script(
            "updateOk, updateError = pcall(IRScene.apply)",
            sol::script_pass_on_error
        );
    });
    const auto renderApply = makePassSystem(ticks[1], [this]() {
        m_lua.lua().safe_script(
            "renderOk, renderError = pcall(IRScene.apply)",
            sol::script_pass_on_error
        );
    });
    const auto playUpdate = makePassSystem(ticks[2]);
    const auto playRender = makePassSystem(ticks[3]);
    setId("updateApplyId", updateApply);
    setId("renderApplyId", renderApply);
    setId("playUpdateId", playUpdate);
    setId("playRenderId", playRender);
    runScript(R"lua(
        Scene = IREnum.register("ScenePhase", { "TITLE", "PLAY", "PAUSE" })
        IRScene.define {
            states = Scene,
            defs = {
                [Scene.TITLE] = { update = { updateApplyId }, render = { renderApplyId } },
                [Scene.PLAY] = { update = { playUpdateId }, render = { playRenderId } },
                [Scene.PAUSE] = { update = {}, render = {} },
            },
            transitions = { [Scene.TITLE] = { Scene.PLAY } },
        }
        IRScene.request(Scene.TITLE)
        assert(IRScene.apply())
        IRScene.request(Scene.PLAY)
    )lua");

    m_systemManager.executePipeline(IRTime::UPDATE);
    m_systemManager.executePipeline(IRTime::RENDER);
    runScript(R"lua(
        assert(not updateOk and string.find(updateError, "UPDATE"))
        assert(not renderOk and string.find(renderError, "RENDER"))
        assert(IRScene.current() == Scene.TITLE)
    )lua");
    EXPECT_EQ(ticks, (std::array<int, 4>{1, 1, 0, 0}));

    m_systemManager.executePipeline(IRTime::INPUT);
    m_systemManager.executePipeline(IRTime::UPDATE);
    m_systemManager.executePipeline(IRTime::RENDER);
    EXPECT_EQ(ticks, (std::array<int, 4>{1, 1, 1, 1}));
}

} // namespace
