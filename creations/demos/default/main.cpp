#include <irreden/ir_engine.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/math/easing_functions.hpp>
#include <irreden/math/random.hpp>

// COMPONENTS
#include <irreden/entity/components/component_local_transform.hpp>
#include <irreden/update/components/component_velocity_3d.hpp>
#include <irreden/voxel/components/component_voxel_set.hpp>
#include <irreden/update/components/component_goto_easing_3d.hpp>

// PIPELINE SUITES
#include <irreden/render/pipeline_suite_present.hpp>
#include <irreden/render/pipeline_suite_unlit_world.hpp>
#include <irreden/render/pipeline_suite_voxel_update.hpp>

// SYSTEMS (only the stages no suite creates)
#include <irreden/update/systems/system_velocity.hpp>
#include <irreden/update/systems/system_goto_3d.hpp>
#include <irreden/update/systems/system_lifetime.hpp>
#include <irreden/render/systems/system_render_velocity_2d_iso.hpp>

// COMMAND SUITES
#include <irreden/common/command_suite_capture.hpp>
#include <irreden/render/camera_controls.hpp>

#include <list>

namespace {

constexpr IRVideo::AutoScreenshotShot kShots[] = {
    {2.0f, IRMath::vec2(0, 0), 0.0f, "zoom2"},
};

} // namespace

void initSystems();
void initEntities();
void initCommands();

int main(int argc, char **argv) {
    IR_LOG_INFO("Starting creation: default");

    IREngine::init(argc, argv);
    initSystems();
    initCommands();
    initEntities();
    IREngine::gameLoop();

    return 0;
}

void initSystems() {
    std::list<IRSystem::SystemId> updatePipeline{
        IRSystem::createSystem<IRSystem::VELOCITY_3D>(),
        IRSystem::createSystem<IRSystem::GOTO_3D>()
    };
    updatePipeline.splice(
        updatePipeline.end(),
        IRPrefab::Pipeline::voxelUpdate(
            {.omit_ = {
                 IRSystem::LOD_UPDATE,
                 IRSystem::REBUILD_GRID_VOXELS,
                 IRSystem::REBUILD_GRID_VOXELS_IMPLICIT
             }}
        )
    );
    updatePipeline.push_back(IRSystem::createSystem<IRSystem::LIFETIME>());
    IRSystem::registerPipeline(IRTime::Events::UPDATE, updatePipeline);

    std::list<IRSystem::SystemId> renderPipeline = IRPrefab::Camera::standardControlSystems();
    renderPipeline.push_back(IRSystem::createSystem<IRSystem::RENDERING_VELOCITY_2D_ISO>());
    renderPipeline.splice(renderPipeline.end(), IRPrefab::Pipeline::unlitWorld());
    renderPipeline.splice(renderPipeline.end(), IRPrefab::Pipeline::present());
    IREngine::appendCaptureSystems(renderPipeline, kShots);
    IRSystem::registerPipeline(IRTime::Events::RENDER, renderPipeline);
}

void initCommands() {
    IRPrefab::Camera::registerStandardKeyboardCommands();
    IRCommand::registerCaptureCommands();
}

void initEntities() {
    const ivec3 partitions = ivec3(2, 2, 2);
    const ivec3 batchSize = IRRender::VoxelPoolConfig::getMaxAllocationSize();

    for (int x = 0; x < partitions.x; x++) {
        for (int y = 0; y < partitions.y; y++) {
            for (int z = 0; z < partitions.z; z++) {
                EntityId parent = IREntity::createEntity(
                    C_LocalTransform{vec3(
                        static_cast<float>(x * 16),
                        static_cast<float>(y * 16),
                        static_cast<float>(z * 16)
                    )}
                );
                auto entities = IREntity::createEntityBatchWithFunctions_Ext(
                    batchSize / partitions,
                    IREntity::CreateEntityExtraParams{.relation = {Relation::CHILD_OF, parent}},
                    [](const IREntity::CreateEntityCallbackParams &) {
                        return C_LocalTransform{vec3(0.0f)};
                    },
                    [batchSize, partitions](const IREntity::CreateEntityCallbackParams &params) {
                        Color color{
                            roundFloatToByte(
                                static_cast<float>(params.index.x) / (batchSize.x / partitions.x)
                            ),
                            roundFloatToByte(
                                static_cast<float>(params.index.y) / (batchSize.y / partitions.y)
                            ),
                            roundFloatToByte(
                                static_cast<float>(params.index.z) / (batchSize.z / partitions.z)
                            ),
                            255
                        };
                        return C_VoxelSetNew(
                            ivec3(1, 1, 1),
                            color
                        );
                    },
                    [](const IREntity::CreateEntityCallbackParams &params) {
                        return C_GotoEasing3D{
                            vec3(0, 0, 0),
                            vec3(params.index.x, params.index.y, params.index.z),
                            (-params.index.x + -params.index.y + -params.index.z + 700) / 100.0f,
                            IREasingFunctions::kBounceEaseOut
                        };
                    },
                    [](const IREntity::CreateEntityCallbackParams &) {
                        return C_Lifetime{IRMath::randomInt(0, 1000)};
                    },
                    [batchSize, partitions](const IREntity::CreateEntityCallbackParams &params) {
                        int face = (params.index.x + params.index.y + params.index.z) % 3;
                        if (face == 0) {
                            return C_Velocity3D{vec3(IRMath::randomFloat(-80, 80), 0, 0)};
                        }
                        if (face == 1) {
                            return C_Velocity3D{vec3(0, IRMath::randomFloat(-80, 80), 0)};
                        }
                        if (face == 2) {
                            return C_Velocity3D{vec3(0, 0, IRMath::randomFloat(-80, 80))};
                        }

                        return C_Velocity3D{vec3(0, 0, 0)};
                    }
                );
            }
        }
    }
}
