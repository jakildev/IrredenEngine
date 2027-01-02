#include <gtest/gtest.h>

// metal-cpp must precede the engine headers that open `IRRender`, whose `Buffer`
// it would otherwise name.
#include "../common/headless_gpu.hpp"

#include <irreden/common/modifier.hpp>
#include <irreden/entity/components/component_local_transform.hpp>
#include <irreden/entity/components/component_world_transform.hpp>
#include <irreden/ir_entity.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/render/active_canvas.hpp>
#include <irreden/render/buffer.hpp>
#include <irreden/render/components/component_canvas_ao_texture.hpp>
#include <irreden/render/components/component_canvas_light_volume.hpp>
#include <irreden/render/components/component_canvas_sun_shadow.hpp>
#include <irreden/render/components/component_triangle_canvas_textures.hpp>
#include <irreden/render/components/component_trixel_canvas_render_behavior.hpp>
#include <irreden/render/pipeline_suite_create.hpp>
#include <irreden/render/rendering_rm.hpp>
#include <irreden/render/shader.hpp>
#include <irreden/render/shapes_2d.hpp>
#include <irreden/render/vao.hpp>
#include <irreden/render/vertex_attributes.hpp>
#include <irreden/script/lua_creation_host.hpp>
#include <irreden/update/components/component_velocity_3d.hpp>
#include <irreden/voxel/components/component_voxel_set.hpp>

#include <algorithm>
#include <filesystem>
#include <list>
#include <memory>
#include <string>
#include <vector>

namespace {

using IRPrefab::Pipeline::StageOptions;
using IRSystem::SystemId;

// A stand-in for the render suites, whose stages need a GPU device: each stage
// is an empty system named after its `SystemName` value, created in the order
// `resolve()` gives.
template <const auto &Table> std::list<SystemId> namedSuite(const StageOptions &options) {
    std::list<SystemId> ids;
    for (const IRSystem::SystemName name : IRPrefab::Pipeline::resolve(Table, options)) {
        ids.push_back(IRSystem::createFrameSystem(std::to_string(static_cast<int>(name)), [] {}));
    }
    return ids;
}

IRScript::LuaPipelineStages headlessStages() {
    IRScript::LuaPipelineStages stages = IRScript::engineLuaPipelineStages();
    stages.worldRender_ = namedSuite<IRPrefab::Pipeline::kWorldRender>;
    stages.unlitWorld_ = namedSuite<IRPrefab::Pipeline::kUnlitWorld>;
    stages.present_ = namedSuite<IRPrefab::Pipeline::kPresent>;
    return stages;
}

// The Lua state must outlive managers that may own captured sol::function
// references. See test/CLAUDE.md §"Lua seam tests".
class LuaCreationHostTest : public testing::Test {
  protected:
    LuaCreationHostTest() {
        m_lua.bindLuaDrivenEcs();
        IRScript::bindLuaPipelineSuites(m_lua, headlessStages());
        IRScript::bindLuaCapture(m_lua, m_shots);
    }

    std::vector<std::string> runForNames(const std::string &chunk) {
        sol::protected_function_result result =
            m_lua.lua().safe_script(chunk, sol::script_pass_on_error);
        std::vector<std::string> names;
        if (!result.valid()) {
            ADD_FAILURE() << sol::error{result}.what();
            return names;
        }
        const sol::table ids = result.get<sol::table>();
        for (std::size_t i = 1; i <= ids.size(); ++i) {
            names.push_back(
                m_systems.getSystemName(static_cast<SystemId>(ids.get<lua_Integer>(i)))
            );
        }
        return names;
    }

    std::string errorOf(const std::string &chunk) {
        sol::protected_function_result result =
            m_lua.lua().safe_script(chunk, sol::script_pass_on_error);
        if (result.valid()) {
            ADD_FAILURE() << "expected a Lua error from: " << chunk;
            return {};
        }
        return sol::error{result}.what();
    }

    void expectError(const std::string &chunk, const std::string &fragment) {
        const std::string message = errorOf(chunk);
        EXPECT_NE(message.find(fragment), std::string::npos) << message;
    }

    void run(const std::string &chunk) {
        sol::protected_function_result result =
            m_lua.lua().safe_script(chunk, sol::script_pass_on_error);
        ASSERT_TRUE(result.valid()) << sol::error{result}.what();
    }

    static std::vector<std::string> named(std::initializer_list<IRSystem::SystemName> names) {
        std::vector<std::string> out;
        for (const IRSystem::SystemName name : names) {
            out.push_back(std::to_string(static_cast<int>(name)));
        }
        return out;
    }

    IRScript::LuaCaptureShots m_shots;
    IRScript::LuaScript m_lua;
    IREntity::EntityManager m_entities;
    IRSystem::SystemManager m_systems;
};

// ---- IRPipeline suites -----------------------------------------------------

TEST_F(LuaCreationHostTest, PresentWithDebugOverlayReturnsIdsInTableOrder) {
    EXPECT_EQ(
        runForNames("return IRPipeline.present{ with = { IRSystem.SystemName.DEBUG_OVERLAY } }"),
        named(
            {IRSystem::TRIXEL_TO_FRAMEBUFFER,
             IRSystem::DEBUG_OVERLAY,
             IRSystem::FRAMEBUFFER_TO_SCREEN,
             IRSystem::GUI_CANVAS_TO_SCREEN}
        )
    );
}

TEST_F(LuaCreationHostTest, SuiteTakesNoOptionsAndHonorsOmit) {
    EXPECT_EQ(runForNames("return IRPipeline.worldRender()").size(), 7u);
    EXPECT_EQ(
        runForNames(
            "return IRPipeline.present{ omit = { IRSystem.SystemName.GUI_CANVAS_TO_SCREEN } }"
        ),
        named({IRSystem::TRIXEL_TO_FRAMEBUFFER, IRSystem::FRAMEBUFFER_TO_SCREEN})
    );
}

TEST_F(LuaCreationHostTest, UnlitWorldReturnsIdsInTableOrder) {
    EXPECT_EQ(
        runForNames(
            "return IRPipeline.unlitWorld{ with = { IRSystem.SystemName.SHAPES_TO_TRIXEL } }"
        ),
        named({IRSystem::VOXEL_TO_TRIXEL_STAGE_1, IRSystem::SHAPES_TO_TRIXEL})
    );
    EXPECT_EQ(
        runForNames("return IRPipeline.unlitWorld()"),
        named({IRSystem::VOXEL_TO_TRIXEL_STAGE_1})
    );
    expectError(
        "IRPipeline.unlitWorld{ with = { IRSystem.SystemName.COMPUTE_VOXEL_AO } }",
        "COMPUTE_VOXEL_AO, which is not a stage of this suite"
    );
}

TEST_F(LuaCreationHostTest, EngineVoxelUpdateSuiteCreatesRegisteredStages) {
    run(R"lua(
        local S = IRSystem.SystemName
        ids = IRPipeline.voxelUpdate{
            omit = { S.LOD_UPDATE, S.REBUILD_GRID_VOXELS, S.REBUILD_GRID_VOXELS_IMPLICIT },
        }
        assert(#ids == 2)
        assert(ids[1] == IRSystem.findSystem(S.PROPAGATE_TRANSFORM))
        assert(ids[2] == IRSystem.findSystem(S.UPDATE_VOXEL_SET_CHILDREN))
    )lua");
}

TEST_F(LuaCreationHostTest, SuiteRejectsBadOptionsBeforeCreatingAnything) {
    expectError(
        "IRPipeline.present{ with = { IRSystem.SystemName.LIFETIME } }",
        "LIFETIME, which is not a stage of this suite"
    );
    expectError("IRPipeline.present{ with = { IRSystem.SystemName.TYPO } }", "`with` is empty");
    expectError("IRPipeline.present{ with = { 'DEBUG_OVERLAY' } }", "IRSystem.SystemName value");
    expectError("IRPipeline.present{ wiht = {} }", "unknown option (expected with, omit)");
    expectError("IRPipeline.present(3)", "options must be a table");
    expectError(
        "IRPipeline.worldRender{ omit = { IRSystem.SystemName.VOXEL_TO_TRIXEL_STAGE_1 } }",
        "needs VOXEL_TO_TRIXEL_STAGE_1"
    );
    EXPECT_EQ(IRSystem::createFrameSystem("first", [] {}), SystemId{0});
}

TEST_F(LuaCreationHostTest, SuiteRejectsAStageThatAlreadyExists) {
    run(R"lua(
        local S = IRSystem.SystemName
        omit = { S.LOD_UPDATE, S.REBUILD_GRID_VOXELS, S.REBUILD_GRID_VOXELS_IMPLICIT }
        IRPipeline.voxelUpdate{ omit = omit }
    )lua");
    expectError("IRPipeline.voxelUpdate{ omit = omit }", "PROPAGATE_TRANSFORM already exists");
}

// ---- IRPipeline.system -----------------------------------------------------

TEST_F(LuaCreationHostTest, SystemCreatesOnceThenFinds) {
    run(R"lua(
        local name = IRSystem.SystemName.LIFETIME
        assert(IRSystem.findSystem(name) == nil)
        local id = IRPipeline.system(name)
        assert(IRPipeline.system(name) == id)
        assert(IRSystem.systemId(name) == id)
    )lua");
}

TEST_F(LuaCreationHostTest, SystemCreatesWidgetLabelRenderer) {
    run(R"lua(
        local name = IRSystem.SystemName.WIDGET_RENDER_LABEL
        assert(IRSystem.findSystem(name) == nil)
        local id = IRPipeline.system(name)
        assert(id ~= nil and id == IRSystem.findSystem(name))
    )lua");
}

TEST_F(LuaCreationHostTest, SystemOutsideTheTableRaisesNamingTheTableFile) {
    const std::string message = errorOf("IRPipeline.system(IRSystem.SystemName.WIDGET_INPUT)");
    EXPECT_NE(message.find("WIDGET_INPUT"), std::string::npos) << message;
    EXPECT_NE(message.find("engine/script/src/lua_creation_host.cpp"), std::string::npos)
        << message;
    expectError("IRPipeline.system(IRSystem.SystemName.TYPO)", "IRSystem.SystemName value");
}

TEST_F(LuaCreationHostTest, SystemRejectsEverySuiteStage) {
    const auto expectRejected = [&](std::span<const IRPrefab::Pipeline::StageRow> rows) {
        for (const auto &row : rows) {
            expectError(
                "IRPipeline.system(" + std::to_string(static_cast<int>(row.name_)) + ")",
                "is a suite stage; create it with IRPipeline."
            );
        }
    };
    expectRejected(IRPrefab::Pipeline::kVoxelUpdate);
    expectRejected(IRPrefab::Pipeline::kWorldRender);
    expectRejected(IRPrefab::Pipeline::kUnlitWorld);
    expectRejected(IRPrefab::Pipeline::kPresent);
    expectError(
        "IRPipeline.system(IRSystem.SystemName.VOXEL_TO_TRIXEL_STAGE_1)",
        "VOXEL_TO_TRIXEL_STAGE_1 is a suite stage; create it with IRPipeline.worldRender or "
        "IRPipeline.unlitWorld"
    );
    EXPECT_EQ(IRSystem::createFrameSystem("first", [] {}), SystemId{0});
}

TEST_F(LuaCreationHostTest, OneResolverNameInstallsTheWholeResolver) {
    EXPECT_EQ(IRPrefab::Modifier::globalsEntity(), IREntity::kNullEntity);
    run(R"lua(
        local S = IRSystem.SystemName
        local decay = IRPipeline.system(S.MODIFIER_DECAY)
        assert(decay == IRSystem.findSystem(S.MODIFIER_DECAY))
        assert(IRPipeline.system(S.MODIFIER_RESOLVE_LAMBDA)
            == IRSystem.findSystem(S.MODIFIER_RESOLVE_LAMBDA))
    )lua");
    EXPECT_NE(IRPrefab::Modifier::globalsEntity(), IREntity::kNullEntity);
}

TEST_F(LuaCreationHostTest, StageTableCoversEverySuiteRow) {
    const auto stages = IRScript::engineLuaPipelineStages().stages_;
    const auto expectCovered = [&](std::span<const IRPrefab::Pipeline::StageRow> rows) {
        for (const auto &row : rows) {
            EXPECT_EQ(
                std::count_if(
                    stages.begin(),
                    stages.end(),
                    [&](const auto &stage) { return stage.name_ == row.name_; }
                ),
                1
            ) << static_cast<int>(row.name_);
        }
    };
    expectCovered(IRPrefab::Pipeline::kVoxelUpdate);
    expectCovered(IRPrefab::Pipeline::kWorldRender);
    expectCovered(IRPrefab::Pipeline::kUnlitWorld);
    expectCovered(IRPrefab::Pipeline::kPresent);
}

// ---- the engine's world suites on a real device -------------------------------

// Everything a hosted script's `IRPipeline` touches, on the live test device.
// Declaration order is teardown order reversed: the Lua state outlives the
// managers, and the GPU resources outlive the entities that release them.
struct GpuHost {
    GpuHost() {
        lua_.bindLuaDrivenEcs();
        IRScript::bindLuaPipelineSuites(lua_);
    }

    IRScript::LuaScript lua_;
    IRRender::RenderingResourceManager resources_;
    IREntity::EntityManager entities_;
    IRSystem::SystemManager systems_;
};

class LuaCreationHostGpuTest : public IRTest::HeadlessGpuTest {
  protected:
    void SetUp() override {
        IRTest::HeadlessGpuTest::SetUp();
        if (IsSkipped()) {
            return;
        }
        m_previousDirectory = std::filesystem::current_path();
        std::filesystem::current_path(IR_LUA_HOST_FIXTURE_DIR);
        m_host = std::make_unique<GpuHost>();
    }

    void TearDown() override {
        IRRender::setHeadlessActiveCanvasEntity(IREntity::kNullEntity);
        m_host.reset();
        if (!m_previousDirectory.empty()) {
            std::filesystem::current_path(m_previousDirectory);
        }
        IRTest::HeadlessGpuTest::TearDown();
    }

    std::unique_ptr<GpuHost> m_host;
    std::filesystem::path m_previousDirectory;
};

TEST_F(LuaCreationHostGpuTest, WorldRenderCreatesTheLitStagesAndLightsTheActiveCanvas) {
    if (IsSkipped()) {
        return;
    }
    using namespace IRComponents;
    const IRMath::ivec2 size(16, 8);
    const IREntity::EntityId canvas = IREntity::createEntity(C_TriangleCanvasTextures{size});
    const IREntity::EntityId other = IREntity::createEntity(C_TriangleCanvasTextures{size});
    IRRender::setHeadlessActiveCanvasEntity(canvas);
    ASSERT_FALSE(IREntity::getComponentOptional<C_CanvasAOTexture>(canvas).has_value());

    sol::protected_function_result result = m_host->lua_.lua().safe_script(
        R"lua(
            local S = IRSystem.SystemName
            local ids = IRPipeline.worldRender()
            local expected = {
                S.BUILD_LIGHT_OCCLUSION_GRID, S.VOXEL_TO_TRIXEL_STAGE_1, S.COMPUTE_VOXEL_AO,
                S.BAKE_SUN_SHADOW_MAP, S.COMPUTE_SUN_SHADOW, S.COMPUTE_LIGHT_VOLUME,
                S.LIGHTING_TO_TRIXEL,
            }
            assert(#ids == #expected, "created " .. #ids .. " stages")
            for i, name in ipairs(expected) do
                assert(ids[i] == IRSystem.findSystem(name), "stage " .. i .. " is out of order")
            end
        )lua",
        sol::script_pass_on_error
    );
    ASSERT_TRUE(result.valid()) << sol::error{result}.what();

    const auto ao = IREntity::getComponentOptional<C_CanvasAOTexture>(canvas);
    const auto sunShadow = IREntity::getComponentOptional<C_CanvasSunShadow>(canvas);
    ASSERT_TRUE(ao.has_value());
    ASSERT_TRUE(sunShadow.has_value());
    EXPECT_EQ(ao.value()->getTexture()->getSize(), IRMath::uvec2(size));
    EXPECT_EQ(sunShadow.value()->getTexture()->getSize(), IRMath::uvec2(size));
    EXPECT_TRUE(IREntity::getComponentOptional<C_CanvasLightVolume>(canvas).has_value());
    EXPECT_TRUE(IREntity::getComponentOptional<C_TrixelCanvasRenderBehavior>(canvas).has_value());

    EXPECT_FALSE(IREntity::getComponentOptional<C_CanvasAOTexture>(other).has_value());
}

TEST_F(LuaCreationHostGpuTest, UnlitWorldCreatesTheVoxelStageAndLeavesTheCanvasUnlit) {
    if (IsSkipped()) {
        return;
    }
    using namespace IRComponents;
    const IREntity::EntityId canvas =
        IREntity::createEntity(C_TriangleCanvasTextures{IRMath::ivec2(16, 8)});
    IRRender::setHeadlessActiveCanvasEntity(canvas);

    sol::protected_function_result result = m_host->lua_.lua().safe_script(
        R"lua(
            local S = IRSystem.SystemName
            local ids = IRPipeline.unlitWorld()
            assert(#ids == 1, "created " .. #ids .. " stages")
            assert(ids[1] == IRSystem.findSystem(S.VOXEL_TO_TRIXEL_STAGE_1))
        )lua",
        sol::script_pass_on_error
    );
    ASSERT_TRUE(result.valid()) << sol::error{result}.what();
    EXPECT_FALSE(IREntity::getComponentOptional<C_CanvasAOTexture>(canvas).has_value());
    EXPECT_FALSE(IREntity::getComponentOptional<C_CanvasSunShadow>(canvas).has_value());
    EXPECT_FALSE(IREntity::getComponentOptional<C_CanvasLightVolume>(canvas).has_value());
}

TEST_F(LuaCreationHostGpuTest, SystemCreatesCanvasTextStages) {
    if (IsSkipped()) {
        return;
    }
    sol::protected_function_result result = m_host->lua_.lua().safe_script(
        R"lua(
            local S = IRSystem.SystemName
            assert(IRPipeline.system(S.TEXT_TO_TRIXEL) == IRSystem.findSystem(S.TEXT_TO_TRIXEL))
            assert(IRPipeline.system(S.CANVAS_DRAW) == IRSystem.findSystem(S.CANVAS_DRAW))
        )lua",
        sol::script_pass_on_error
    );
    ASSERT_TRUE(result.valid()) << sol::error{result}.what();
    EXPECT_NE(
        IRRender::getNamedResourceOrNull<IRRender::ShaderProgram>("TextToTrixelProgram"),
        nullptr
    );
    EXPECT_NE(
        IRRender::getNamedResourceOrNull<IRRender::Buffer>("GlyphDrawCommandBuffer"),
        nullptr
    );
    EXPECT_NE(
        IRRender::getNamedResourceOrNull<IRRender::ShaderProgram>("CanvasImageToTrixelProgram"),
        nullptr
    );
}

TEST_F(LuaCreationHostGpuTest, RegistersNativeLabelRenderPipeline) {
    if (IsSkipped()) {
        return;
    }

    // The screen passes look up the quad normally created by RenderManager.
    const auto *vertices = IRRender::createResource<IRRender::Buffer>(
                               IRShapes2D::kQuadVertices,
                               sizeof(IRShapes2D::kQuadVertices),
                               0
    )
                               .second;
    const auto *indices = IRRender::createResource<IRRender::Buffer>(
                              IRShapes2D::kQuadIndices,
                              sizeof(IRShapes2D::kQuadIndices),
                              0
    )
                              .second;
    IRRender::createNamedResource<IRRender::VAO>(
        "QuadVAO",
        vertices,
        indices,
        1,
        &IRRender::kAttrFloat2
    );

    sol::protected_function_result result = m_host->lua_.lua().safe_script(
        R"lua(
            local S = IRSystem.SystemName
            local render = {
                IRPipeline.system(S.TEXT_TO_TRIXEL),
                IRPipeline.system(S.WIDGET_RENDER_LABEL),
            }
            local present = IRPipeline.present({
                with = { S.SCREEN_TEXT },
                omit = { S.TRIXEL_TO_FRAMEBUFFER, S.FRAMEBUFFER_TO_SCREEN },
            })
            for _, id in ipairs(present) do
                table.insert(render, id)
            end
            IRSystem.registerPipeline(IRTime.RENDER, render)
        )lua",
        sol::script_pass_on_error
    );
    ASSERT_TRUE(result.valid()) << sol::error{result}.what();

    std::vector<SystemId> registered;
    for (const auto &group : m_host->systems_.getPipelineGroups(IRTime::Events::RENDER)) {
        registered.insert(registered.end(), group.begin(), group.end());
    }
    const std::vector<SystemId> expected{
        IRSystem::findSystem(IRSystem::TEXT_TO_TRIXEL),
        IRSystem::findSystem(IRSystem::WIDGET_RENDER_LABEL),
        IRSystem::findSystem(IRSystem::GUI_CANVAS_TO_SCREEN),
        IRSystem::findSystem(IRSystem::SCREEN_TEXT),
    };
    EXPECT_EQ(registered, expected);
}

// ---- IRCapture.setShots ----------------------------------------------------

TEST_F(LuaCreationHostTest, ShotTableDefaultsToOneShot) {
    ASSERT_EQ(m_shots.shots().size(), 1u);
    EXPECT_STREQ(m_shots.shots()[0].label_, "default");
}

TEST_F(LuaCreationHostTest, SetShotsFillsTheTableAndTheLastCallWins) {
    run("IRCapture.setShots{ { zoom = 1, x = 0, y = 0, label = 'replaced' } }");
    run(R"lua(
        IRCapture.setShots{
            { zoom = 4, x = 1.5, y = -2, label = "first" },
            { zoom = 0.5, x = 0, y = 0, yaw = 0.25, label = "a_label_past_the_small_string_size" },
        }
    )lua");
    m_lua.lua().collect_garbage();
    const auto &shots = m_shots.shots();
    ASSERT_EQ(shots.size(), 2u);
    EXPECT_FLOAT_EQ(shots[0].zoom_, 4.0f);
    EXPECT_FLOAT_EQ(shots[0].cameraIso_.x, 1.5f);
    EXPECT_FLOAT_EQ(shots[0].cameraIso_.y, -2.0f);
    EXPECT_FLOAT_EQ(shots[0].yawRadians_, 0.0f);
    EXPECT_STREQ(shots[0].label_, "first");
    EXPECT_FLOAT_EQ(shots[1].yawRadians_, 0.25f);
    EXPECT_STREQ(shots[1].label_, "a_label_past_the_small_string_size");
}

TEST_F(LuaCreationHostTest, SetShotsRejectsABadTableAndKeepsTheOldOne) {
    expectError("IRCapture.setShots{}", "at least one shot");
    expectError("IRCapture.setShots{ 4 }", "shot 1 must be a table");
    expectError("IRCapture.setShots{ { 4, 0, 0, 'positional' } }", "unknown option");
    expectError(
        "IRCapture.setShots{ { x = 0, y = 0, label = 'a' } }",
        "`zoom` must be a finite number"
    );
    expectError(
        "IRCapture.setShots{ { zoom = 0, x = 0, y = 0, label = 'a' } }",
        "`zoom` must be positive"
    );
    expectError("IRCapture.setShots{ { zoom = 1, x = 0, y = 0 } }", "`label` must be");
    expectError("IRCapture.setShots{ { zoom = 1, x = 0, y = 0, lable = 'a' } }", "unknown option");
    ASSERT_EQ(m_shots.shots().size(), 1u);
    EXPECT_STREQ(m_shots.shots()[0].label_, "default");
}

TEST_F(LuaCreationHostTest, SetShotsRaisesOnceFrozen) {
    m_shots.freeze();
    expectError(
        "IRCapture.setShots{ { zoom = 1, x = 0, y = 0, label = 'late' } }",
        "while the entry script runs"
    );
}

// ---- registerLuaCreationBindings -------------------------------------------

std::vector<std::string> g_codegenCalls;
IRScript::LuaScript *g_codegenScript = nullptr;

class LuaCreationHostBindingsTest : public testing::Test {
  protected:
    void SetUp() override {
        g_codegenCalls.clear();
        g_codegenScript = &m_lua;
    }
    void TearDown() override {
        g_codegenScript = nullptr;
    }

    void run(const std::string &chunk) {
        sol::protected_function_result result =
            m_lua.lua().safe_script(chunk, sol::script_pass_on_error);
        ASSERT_TRUE(result.valid()) << sol::error{result}.what();
    }

    IRScript::LuaCaptureShots m_shots;
    IRScript::LuaScript m_lua;
    IREntity::EntityManager m_entities;
    IRSystem::SystemManager m_systems;
};

TEST_F(LuaCreationHostBindingsTest, CodegenRunsComponentsThenModeThenSystems) {
    IRScript::LuaCreationCodegen codegen{};
    codegen.defaultMode_ = IRScript::EcsMode::CODEGEN;
    codegen.registerComponents_ = [](IRScript::LuaScript &script) {
        // `IRComponent` exists only after bindLuaDrivenEcs().
        const bool ecsBound = script.lua()["IRComponent"].valid();
        const bool modeUnset = script.ecsDefaultMode() == IRScript::EcsMode::EVAL;
        g_codegenCalls.push_back(ecsBound && modeUnset ? "components" : "components out of order");
    };
    codegen.registerSystems_ = [] {
        const bool modeSet = g_codegenScript->ecsDefaultMode() == IRScript::EcsMode::CODEGEN;
        g_codegenCalls.push_back(modeSet ? "systems" : "systems before mode");
    };
    IRScript::registerLuaCreationBindings(m_lua, m_shots, codegen);
    EXPECT_EQ(g_codegenCalls, (std::vector<std::string>{"components", "systems"}));
}

TEST_F(LuaCreationHostBindingsTest, WithoutCodegenTheDefaultModeIsEval) {
    IRScript::registerLuaCreationBindings(m_lua, m_shots);
    EXPECT_EQ(m_lua.ecsDefaultMode(), IRScript::EcsMode::EVAL);
}

TEST_F(LuaCreationHostBindingsTest, BindsCanvasText) {
    IRScript::registerLuaCreationBindings(m_lua, m_shots);
    run(R"lua(
        assert(type(IRCanvas) == "table")
        assert(type(IRCanvas.text) == "function")
    )lua");
}

TEST_F(LuaCreationHostBindingsTest, StandardComponentsAttachFromLua) {
    IRScript::registerLuaCreationBindings(m_lua, m_shots);
    const IREntity::EntityId entity = IREntity::createEntity();
    m_lua.lua()["entity"] = IRScript::LuaEntity{entity};
    run(R"lua(
        IREntity.addLuaComponent(entity, IRComponent.C_LocalTransform, {
            translation = { x = 1, y = 2, z = 3 }, scale = { x = 2, y = 2, z = 2 },
        })
        IREntity.addLuaComponent(entity, IRComponent.C_WorldTransform, {
            rotation = { x = 0, y = 0, z = 1, w = 0 },
        })
        IREntity.addLuaComponent(entity, IRComponent.C_Velocity3D, { velocity = vec3.new(4, 5, 6) })
    )lua");
    const auto &local = IREntity::getComponent<IRComponents::C_LocalTransform>(entity);
    EXPECT_EQ(local.translation_, IRMath::vec3(1, 2, 3));
    EXPECT_EQ(local.scale_, IRMath::vec3(2, 2, 2));
    EXPECT_EQ(local.rotation_, IRComponents::C_LocalTransform{}.rotation_);
    EXPECT_EQ(
        IREntity::getComponent<IRComponents::C_WorldTransform>(entity).rotation_,
        IRMath::vec4(0, 0, 1, 0)
    );
    EXPECT_EQ(
        IREntity::getComponent<IRComponents::C_Velocity3D>(entity).velocity_,
        IRMath::vec3(4, 5, 6)
    );
}

TEST_F(LuaCreationHostBindingsTest, AttachRejectsBadOverrides) {
    IRScript::registerLuaCreationBindings(m_lua, m_shots);
    m_lua.lua()["entity"] = IRScript::LuaEntity{IREntity::createEntity()};
    run(R"lua(
        local C = IRComponent
        local function rejects(component, fields, fragment)
            local ok, message = pcall(IREntity.addLuaComponent, entity, component, fields)
            assert(not ok and string.find(message, fragment, 1, true), tostring(message))
        end
        rejects(C.C_LocalTransform, { translaton = { x = 1 } }, "C_LocalTransform: unknown option")
        rejects(C.C_Velocity3D, { speed = 1 }, "C_Velocity3D: unknown option")
        rejects(C.C_VoxelSetNew, nil, "`size` must be a positive ivec3")
        rejects(C.C_VoxelSetNew, { size = ivec3.new(1, 1, 1), anchor = 99 }, "EntityAnchor value")
    )lua");
}

} // namespace
