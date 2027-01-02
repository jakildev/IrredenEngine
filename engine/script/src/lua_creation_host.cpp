#include <irreden/script/lua_creation_host.hpp>

#include <irreden/ir_engine.hpp>
#include <irreden/script/ir_script_utils.hpp>
#include <irreden/script/lua_bindings_default.hpp>

#include <irreden/common/components/component_local_transform_lua.hpp>
#include <irreden/common/components/component_world_transform_lua.hpp>
#include <irreden/update/components/component_velocity_3d_lua.hpp>
#include <irreden/voxel/components/component_voxel_set_lua.hpp>

#include <irreden/common/modifier.hpp>
#include <irreden/render/active_canvas.hpp>
#include <irreden/render/pipeline_suite_present.hpp>
#include <irreden/render/pipeline_suite_unlit_world.hpp>
#include <irreden/render/pipeline_suite_voxel_update.hpp>
#include <irreden/render/pipeline_suite_world_render.hpp>
#include <irreden/render/systems/system_build_distance_hiz.hpp>
#include <irreden/render/systems/system_canvas_draw.hpp>
#include <irreden/render/systems/system_debug_overlay.hpp>
#include <irreden/render/systems/system_entity_canvas_to_framebuffer.hpp>
#include <irreden/render/systems/system_fog_los_build.hpp>
#include <irreden/render/systems/system_fog_to_trixel.hpp>
#include <irreden/render/systems/system_gate_voxel_sets_by_lod.hpp>
#include <irreden/render/systems/system_render_stateless_particles_to_trixel.hpp>
#include <irreden/render/systems/system_resolve_per_axis_screen_depth.hpp>
#include <irreden/render/systems/system_screen_text.hpp>
#include <irreden/render/systems/system_screen_text_to_framebuffer.hpp>
#include <irreden/render/systems/system_shapes_to_trixel.hpp>
#include <irreden/render/systems/system_sprites_to_screen.hpp>
#include <irreden/render/systems/system_text_to_trixel.hpp>
#include <irreden/render/systems/system_update_joint_matrices.hpp>
#include <irreden/render/systems/system_update_voxel_positions_gpu.hpp>
#include <irreden/render/systems/system_widget_render_label.hpp>
#include <irreden/spatial/systems/system_build_spatial_index.hpp>
#include <irreden/update/systems/system_lifetime.hpp>
#include <irreden/update/systems/system_velocity.hpp>

#include <algorithm>
#include <list>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace IRScript {

namespace {

using IRPrefab::Pipeline::CreateEdge;
using IRPrefab::Pipeline::kCreateEdges;
using IRPrefab::Pipeline::kPresent;
using IRPrefab::Pipeline::kUnlitWorld;
using IRPrefab::Pipeline::kVoxelUpdate;
using IRPrefab::Pipeline::kWorldRender;
using IRPrefab::Pipeline::rowIndex;
using IRPrefab::Pipeline::stage;
using IRPrefab::Pipeline::Stage;
using IRPrefab::Pipeline::StageOptions;
using IRPrefab::Pipeline::StageRow;

constexpr const char *kStageTableFile = "engine/script/src/lua_creation_host.cpp";
constexpr int kCaptureSettleFrames = 3;

struct LuaSuite {
    const char *name_;
    std::span<const StageRow> rows_;
    LuaPipelineStages::SuiteFn LuaPipelineStages::*create_;
};

constexpr LuaSuite kSuites[] = {
    {"voxelUpdate", kVoxelUpdate, &LuaPipelineStages::voxelUpdate_},
    {"worldRender", kWorldRender, &LuaPipelineStages::worldRender_},
    {"unlitWorld", kUnlitWorld, &LuaPipelineStages::unlitWorld_},
    {"present", kPresent, &LuaPipelineStages::present_},
};

constexpr std::string_view kSuiteKeys[] = {"with", "omit"};
constexpr std::string_view kShotKeys[] = {"zoom", "x", "y", "yaw", "label"};
constexpr std::string_view kTransformKeys[] = {"translation", "rotation", "scale"};
constexpr std::string_view kVelocityKeys[] = {"velocity"};
constexpr std::string_view kVoxelSetKeys[] = {"size", "color", "anchor"};

// `registerResolverPipeline` creates all six resolver systems at once, so the
// first one a script asks for installs the set.
template <IRSystem::SystemName N> Stage resolverStage() {
    return {N, [] {
                IRPrefab::Modifier::registerResolverPipeline();
                return IRSystem::findSystem(N);
            }};
}

// Every row of the suite tables, then the systems outside a suite.
const Stage kStages[] = {
    stage<IRSystem::LOD_UPDATE>(),
    stage<IRSystem::GATE_VOXEL_SETS_BY_LOD>(),
    stage<IRSystem::PROPAGATE_TRANSFORM>(),
    stage<IRSystem::UPDATE_VOXEL_SET_CHILDREN>(),
    stage<IRSystem::REBUILD_GRID_VOXELS>(),
    stage<IRSystem::REBUILD_GRID_VOXELS_IMPLICIT>(),

    stage<IRSystem::BUILD_LIGHT_OCCLUSION_GRID>(),
    stage<IRSystem::FOG_LOS_BUILD>(),
    stage<IRSystem::UPDATE_JOINT_MATRICES>(),
    stage<IRSystem::UPDATE_VOXEL_POSITIONS_GPU>(),
    stage<IRSystem::VOXEL_TO_TRIXEL_STAGE_1>(),
    stage<IRSystem::SHAPES_TO_TRIXEL>(),
    stage<IRSystem::RENDER_STATELESS_PARTICLES_TO_TRIXEL>(),
    stage<IRSystem::COMPUTE_VOXEL_AO>(),
    stage<IRSystem::RESOLVE_PER_AXIS_SCREEN_DEPTH>(),
    stage<IRSystem::COMPUTE_DISTANCE_HIZ>(),
    stage<IRSystem::BAKE_SUN_SHADOW_MAP>(),
    stage<IRSystem::COMPUTE_SUN_SHADOW>(),
    stage<IRSystem::COMPUTE_LIGHT_VOLUME>(),
    stage<IRSystem::LIGHTING_TO_TRIXEL>(),
    stage<IRSystem::FOG_TO_TRIXEL>(),

    stage<IRSystem::TRIXEL_TO_FRAMEBUFFER>(),
    stage<IRSystem::ENTITY_CANVAS_TO_FRAMEBUFFER>(),
    stage<IRSystem::SCREEN_TEXT_TO_FRAMEBUFFER>(),
    stage<IRSystem::DEBUG_OVERLAY>(),
    stage<IRSystem::FRAMEBUFFER_TO_SCREEN>(),
    stage<IRSystem::SPRITE_TO_SCREEN>(),
    stage<IRSystem::GUI_CANVAS_TO_SCREEN>(),
    stage<IRSystem::SCREEN_TEXT>(),

    stage<IRSystem::TEXT_TO_TRIXEL>(),
    stage<IRSystem::WIDGET_RENDER_LABEL>(),
    stage<IRSystem::CANVAS_DRAW>(),
    stage<IRSystem::LIFETIME>(),
    stage<IRSystem::VELOCITY_3D>(),
    stage<IRSystem::BUILD_SPATIAL_INDEX>(),
    resolverStage<IRSystem::MODIFIER_DECAY>(),
    resolverStage<IRSystem::GLOBAL_MODIFIER_DECAY>(),
    resolverStage<IRSystem::LAMBDA_MODIFIER_DECAY>(),
    resolverStage<IRSystem::MODIFIER_RESOLVE_GLOBAL>(),
    resolverStage<IRSystem::MODIFIER_RESOLVE_EXEMPT>(),
    resolverStage<IRSystem::MODIFIER_RESOLVE_LAMBDA>(),
};

// Unlike the C++ `worldRender()`, this honors `omit_`; `IRPipeline` rejects an
// omission that breaks a create edge.
std::list<IRSystem::SystemId> createWorldRender(const StageOptions &options) {
    std::list<IRSystem::SystemId> ids =
        IRPrefab::Pipeline::detail::createSuite<kWorldRender>(options);
    // OrNull, so a headless test can name the canvas.
    IRPrefab::Lighting::attachToCanvas(IRRender::getActiveCanvasEntityOrNull());
    return ids;
}

std::string systemNameText(IRSystem::SystemName name) {
    switch (name) {
#define IR_SYSTEM_NAME_CASE(name)                                                                  \
    case IRSystem::name:                                                                           \
        return #name;
        IR_SYSTEM_NAMES(IR_SYSTEM_NAME_CASE)
#undef IR_SYSTEM_NAME_CASE
    default:
        return "SystemName " + std::to_string(static_cast<int>(name));
    }
}

bool isNil(const sol::object &object) {
    return !object.valid() || object.get_type() == sol::type::lua_nil;
}

IRSystem::SystemName systemNameFromLua(const std::string &where, const sol::object &value) {
    const auto name = enumFromLua<IRSystem::SystemName>(
        value,
        IRSystem::NULL_SYSTEM,
        static_cast<IRSystem::SystemName>(IRSystem::SYSTEM_NAME_COUNT - 1)
    );
    if (!name) {
        throw sol::error{where + ": expected an IRSystem.SystemName value"};
    }
    return *name;
}

const Stage &
requireStage(const std::string &where, std::span<const Stage> stages, IRSystem::SystemName name) {
    const auto found = std::find_if(stages.begin(), stages.end(), [name](const Stage &candidate) {
        return candidate.name_ == name;
    });
    if (found == stages.end()) {
        throw sol::error{
            where + ": " + systemNameText(name) +
            " is not in the Lua host's stage table (kStages in " + kStageTableFile + ")"
        };
    }
    return *found;
}

std::vector<IRSystem::SystemName> suiteNamesFromLua(
    const std::string &where,
    const sol::table &opts,
    const char *key,
    std::span<const StageRow> rows
) {
    std::vector<IRSystem::SystemName> names;
    const sol::object value = opts[key];
    if (isNil(value)) {
        return names;
    }
    const std::string field = where + ": `" + key + "`";
    if (value.get_type() != sol::type::table) {
        throw sol::error{field + " must be a list of IRSystem.SystemName values"};
    }
    const sol::table list = value.as<sol::table>();
    if (list.size() == 0) {
        throw sol::error{field + " is empty; a misspelled IRSystem.SystemName member reads nil"};
    }
    for (std::size_t i = 1; i <= list.size(); ++i) {
        const IRSystem::SystemName name = systemNameFromLua(field, list.get<sol::object>(i));
        if (rowIndex(rows, name) == rows.size()) {
            throw sol::error{
                field + " names " + systemNameText(name) + ", which is not a stage of this suite"
            };
        }
        names.push_back(name);
    }
    return names;
}

// Raises for every misuse that `resolve()` and `createSystem` only assert on.
void requireCreatable(
    const std::string &where, std::span<const StageRow> rows, const StageOptions &options
) {
    const std::vector<IRSystem::SystemName> names =
        IRPrefab::Pipeline::resolve(rows, options, std::span<const CreateEdge>{});
    const auto selected = [&names](IRSystem::SystemName name) {
        return std::find(names.begin(), names.end(), name) != names.end();
    };
    for (const IRSystem::SystemName name : names) {
        if (IRSystem::findSystem(name) != IRSystem::kNullSystemId) {
            throw sol::error{where + ": " + systemNameText(name) + " already exists"};
        }
    }
    for (const CreateEdge &edge : kCreateEdges) {
        if (rowIndex(rows, edge.provider_) < rows.size() && !selected(edge.provider_) &&
            selected(edge.consumer_)) {
            throw sol::error{
                where + ": " + systemNameText(edge.consumer_) + " needs " +
                systemNameText(edge.provider_) + ", which `omit` drops"
            };
        }
    }
}

// A suite stage created alone would skip the suite's order and dependency checks.
void rejectSuiteStage(const std::string &where, IRSystem::SystemName name) {
    std::string owners;
    for (const LuaSuite &suite : kSuites) {
        if (rowIndex(suite.rows_, name) < suite.rows_.size()) {
            owners +=
                (owners.empty() ? "IRPipeline." : " or IRPipeline.") + std::string{suite.name_};
        }
    }
    if (!owners.empty()) {
        throw sol::error{
            where + ": " + systemNameText(name) + " is a suite stage; create it with " + owners
        };
    }
}

void installSuite(sol::table &pipeline, const LuaSuite &suite, const LuaPipelineStages &host) {
    pipeline[suite.name_] = [name = suite.name_,
                             rows = suite.rows_,
                             stages = host.stages_,
                             create =
                                 host.*suite.create_](sol::object opts, sol::this_state state) {
        const std::string where = std::string{"IRPipeline."} + name;
        const sol::table table = optionsTable(state, opts, where.c_str());
        rejectUnknownKeys(table, kSuiteKeys, where.c_str());
        StageOptions options;
        for (const IRSystem::SystemName added : suiteNamesFromLua(where, table, "with", rows)) {
            options.with_.push_back(requireStage(where, stages, added));
        }
        options.omit_ = suiteNamesFromLua(where, table, "omit", rows);
        requireCreatable(where, rows, options);

        sol::table ids = sol::state_view{state}.create_table();
        lua_Integer index = 1;
        for (const IRSystem::SystemId id : create(options)) {
            ids[index++] = static_cast<lua_Integer>(id);
        }
        return ids;
    };
}

float requireNumber(const std::string &where, const sol::table &table, const char *key) {
    const sol::object value = table[key];
    if (value.get_type() != sol::type::number || !IRMath::isFinite(value.as<float>())) {
        throw sol::error{where + ": `" + key + "` must be a finite number"};
    }
    return value.as<float>();
}

template <typename C> void applyTransformOverrides(C &transform, const sol::table &fields) {
    if (const sol::object value = fields["translation"]; !isNil(value)) {
        transform.translation_ = vec3FromLua(value);
    }
    if (const sol::object value = fields["rotation"]; !isNil(value)) {
        transform.rotation_ = quatFromLua(value);
    }
    if (const sol::object value = fields["scale"]; !isNil(value)) {
        transform.scale_ = vec3FromLua(value);
    }
}

template <typename C> void registerTransformAttach(LuaScript &script, const char *name) {
    script.registerComponentAttachFactory(
        IREntity::getEntityManager().getComponentType<C>(),
        [name](IREntity::EntityId entity, const sol::optional<sol::table> &fields) {
            C transform{};
            if (fields) {
                rejectUnknownKeys(*fields, kTransformKeys, name);
                applyTransformOverrides(transform, *fields);
            }
            IREntity::setComponent(entity, transform);
        }
    );
}

void attachVelocity(IREntity::EntityId entity, const sol::optional<sol::table> &fields) {
    IRComponents::C_Velocity3D velocity{};
    if (fields) {
        rejectUnknownKeys(*fields, kVelocityKeys, "C_Velocity3D");
        if (const sol::object value = (*fields)["velocity"]; !isNil(value)) {
            velocity.velocity_ = vec3FromLua(value);
        }
    }
    IREntity::setComponent(entity, velocity);
}

void attachVoxelSet(IREntity::EntityId entity, const sol::optional<sol::table> &fields) {
    using IRComponents::EntityAnchor;
    IRMath::ivec3 size{0};
    IRMath::Color color = IRMath::IRColors::kGreen;
    EntityAnchor anchor = EntityAnchor::CORNER;
    if (fields) {
        rejectUnknownKeys(*fields, kVoxelSetKeys, "C_VoxelSetNew");
        if (const sol::object value = (*fields)["size"]; !isNil(value)) {
            size = ivec3FromLua(value);
        }
        color = colorOption(*fields, "color", color);
        if (const sol::object value = (*fields)["anchor"]; !isNil(value)) {
            const auto read =
                enumFromLua<EntityAnchor>(value, EntityAnchor::kFirst, EntityAnchor::kLast);
            if (!read) {
                throw sol::error{
                    "C_VoxelSetNew: `anchor` must be an IRComponent.EntityAnchor value"
                };
            }
            anchor = *read;
        }
    }
    if (size.x <= 0 || size.y <= 0 || size.z <= 0) {
        throw sol::error{"C_VoxelSetNew: `size` must be a positive ivec3"};
    }
    IREntity::setComponent(entity, IRComponents::C_VoxelSetNew{size, color, anchor});
}

void appendCaptureSystems(LuaCaptureShots &shots) {
    shots.freeze();
    const int warmupFrames = IREngine::args().autoScreenshotWarmupFrames();
    if (warmupFrames > 0) {
        IRVideo::AutoScreenshotConfig config{};
        config.warmupFrames_ = warmupFrames;
        config.settleFrames_ = kCaptureSettleFrames;
        config.shots_ = shots.shots().data();
        config.numShots_ = static_cast<int>(shots.shots().size());
        IRSystem::appendToPipeline(
            IRTime::Events::RENDER,
            IRVideo::createAutoScreenshotSystem(config)
        );
    }
    std::vector<IRSystem::SystemId> record;
    IRVideo::appendAutoRecordIfRequested(record, IREngine::args().autoRecordFrames());
    for (const IRSystem::SystemId id : record) {
        IRSystem::appendToPipeline(IRTime::Events::RENDER, id);
    }
}

} // namespace

LuaCaptureShots::LuaCaptureShots() {
    assign({IRVideo::AutoScreenshotShot{}}, {"default"});
}

void LuaCaptureShots::assign(
    std::vector<IRVideo::AutoScreenshotShot> shots, std::vector<std::string> labels
) {
    IR_ASSERT(shots.size() == labels.size(), "LuaCaptureShots: one label per shot");
    m_shots = std::move(shots);
    m_labels = std::move(labels);
    for (std::size_t i = 0; i < m_shots.size(); ++i) {
        m_shots[i].label_ = m_labels[i].c_str();
    }
}

LuaPipelineStages engineLuaPipelineStages() {
    return {
        .stages_ = kStages,
        .voxelUpdate_ = IRPrefab::Pipeline::voxelUpdate,
        .worldRender_ = createWorldRender,
        .unlitWorld_ = IRPrefab::Pipeline::unlitWorld,
        .present_ = IRPrefab::Pipeline::present,
    };
}

void bindLuaPipelineSuites(LuaScript &script, const LuaPipelineStages &stages) {
    sol::table pipeline = script.lua().create_named_table("IRPipeline");
    for (const LuaSuite &suite : kSuites) {
        installSuite(pipeline, suite, stages);
    }

    pipeline["system"] = [table = stages.stages_](sol::object value) -> lua_Integer {
        const std::string where = "IRPipeline.system";
        const IRSystem::SystemName name = systemNameFromLua(where, value);
        rejectSuiteStage(where, name);
        const Stage &found = requireStage(where, table, name);
        const IRSystem::SystemId existing = IRSystem::findSystem(name);
        if (existing != IRSystem::kNullSystemId) {
            return static_cast<lua_Integer>(existing);
        }
        return static_cast<lua_Integer>(found.create_());
    };
}

void bindLuaCapture(LuaScript &script, LuaCaptureShots &shots) {
    sol::table capture = script.lua().create_named_table("IRCapture");
    capture["setShots"] = [&shots](sol::table entries) {
        if (shots.frozen()) {
            throw sol::error{"IRCapture.setShots: call it while the entry script runs"};
        }
        if (entries.size() == 0) {
            throw sol::error{"IRCapture.setShots: expected a list of at least one shot"};
        }
        std::vector<IRVideo::AutoScreenshotShot> parsed;
        std::vector<std::string> labels;
        for (std::size_t i = 1; i <= entries.size(); ++i) {
            const std::string where = "IRCapture.setShots: shot " + std::to_string(i);
            const sol::object entry = entries[i];
            if (entry.get_type() != sol::type::table) {
                throw sol::error{where + " must be a table"};
            }
            const sol::table fields = entry.as<sol::table>();
            rejectUnknownKeys(fields, kShotKeys, where.c_str());

            IRVideo::AutoScreenshotShot shot{};
            shot.zoom_ = requireNumber(where, fields, "zoom");
            if (shot.zoom_ <= 0.0f) {
                throw sol::error{where + ": `zoom` must be positive"};
            }
            shot.cameraIso_ = {
                requireNumber(where, fields, "x"),
                requireNumber(where, fields, "y")
            };
            if (!isNil(fields["yaw"])) {
                shot.yawRadians_ = requireNumber(where, fields, "yaw");
            }
            const sol::object label = fields["label"];
            if (label.get_type() != sol::type::string || label.as<std::string>().empty()) {
                throw sol::error{where + ": `label` must be a non-empty string"};
            }
            parsed.push_back(shot);
            labels.push_back(label.as<std::string>());
        }
        shots.assign(std::move(parsed), std::move(labels));
    };
}

void registerLuaCreationComponentPack(LuaScript &script) {
    using namespace IRComponents;
    script
        .registerTypesFromTraits<C_LocalTransform, C_WorldTransform, C_VoxelSetNew, C_Velocity3D>();
    script.registerCreateEntityFunction<C_LocalTransform, C_VoxelSetNew>("createVoxelEntity");

    registerTransformAttach<C_LocalTransform>(script, "C_LocalTransform");
    registerTransformAttach<C_WorldTransform>(script, "C_WorldTransform");
    IREntity::EntityManager &entities = IREntity::getEntityManager();
    script.registerComponentAttachFactory(
        entities.getComponentType<C_Velocity3D>(),
        attachVelocity
    );
    script.registerComponentAttachFactory(
        entities.getComponentType<C_VoxelSetNew>(),
        attachVoxelSet
    );
}

void registerLuaCreationBindings(
    LuaScript &script, LuaCaptureShots &shots, const LuaCreationCodegen &codegen
) {
    script.bindLuaDrivenEcs();
    registerStandardBindings(script);
    registerLuaCreationComponentPack(script);
    script.bindLuaCanvasDraw();
    script.bindLuaCommands();
    script.bindLuaInput();
    bindLuaPipelineSuites(script);
    bindLuaCapture(script, shots);

    if (codegen.registerComponents_ != nullptr) {
        codegen.registerComponents_(script);
    }
    script.setEcsDefaultMode(codegen.defaultMode_);
    if (codegen.registerSystems_ != nullptr) {
        codegen.registerSystems_();
    }
}

int runLuaCreation(int argc, char **argv, const LuaCreationCodegen &codegen) {
    LuaCaptureShots shots;
    IREngine::registerLuaBindings([&shots, &codegen](LuaScript &script) {
        registerLuaCreationBindings(script, shots, codegen);
    });
    IREngine::init(argc, argv);
    IREngine::runScript("main.lua", IREngine::ScriptErrorPolicy::FAIL_RUN);
    appendCaptureSystems(shots);
    return IREngine::gameLoop();
}

} // namespace IRScript
