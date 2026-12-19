#include <irreden/ir_engine.hpp>
#include <irreden/ir_entity.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_video.hpp>
#include <irreden/ir_window.hpp>
#include <irreden/math/random.hpp>

#include <irreden/render/components/component_gpu_particle_pool.hpp>
#include <irreden/render/components/component_triangle_canvas_textures.hpp>
#include <irreden/render/components/component_trixel_canvas_render_behavior.hpp>
#include <irreden/render/gpu_particles.hpp>

#include <irreden/render/camera_controls.hpp>
#include <irreden/render/pipeline_suite_present.hpp>
#include <irreden/render/systems/system_render_gpu_particles_to_trixel.hpp>
#include <irreden/render/systems/system_shapes_to_trixel.hpp>
#include <irreden/render/systems/system_update_gpu_particles.hpp>
#include <irreden/render/systems/system_voxel_to_trixel.hpp>

#include <irreden/common/command_suite_capture.hpp>

#include <cstdint>
#include <list>

using namespace IRComponents;
using namespace IRMath;

namespace {

constexpr int kInitialParticleCount = 1024;
constexpr float kSpawnExtent = 24.0f;    // half-extent of the spawn cube (voxels)
constexpr float kVelocityRange = 6.0f;   // ± voxels/second
constexpr float kLifetimeSeconds = 8.0f; // long enough that all 6 shots see live particles

// Render-reference fixture: one stationary particle is the kernel's only
// writer, so its pixels depend on neither the render clock nor which of two
// same-depth writers stores colour last. The off-lattice position rounds
// differently when scaled before rounding than after, so a subdivided raster
// shows whether placement scales the position first.
constexpr vec3 kFixtureParticlePosition = vec3(1.3f, -0.7f, 0.3f);
constexpr float kFixtureLifetimeSeconds = 3600.0f;
constexpr Color kFixtureParticleColor = Color{255, 96, 32, 255};
constexpr vec3 kFixtureExpiredPosition = vec3(-1.5f, 0.5f, 0.0f);
constexpr vec3 kFixtureMovingPosition = vec3(0.0f, 1.5f, 0.0f);

constexpr IRVideo::AutoScreenshotShot kShots[] = {
    {0.5f, vec2(0, 0), 0.0f, "fit_field"},
    {1.0f, vec2(0, 0), 0.0f, "zoom1_origin"},
    {2.0f, vec2(0, 0), 0.0f, "zoom2_origin"},
};

int g_autoWarmupFrames = 0;
int g_spawnsPerFrame = 0; // T-159 continuous-emitter verification knob
std::uint32_t g_particleCapacity = IRRender::kGpuParticlePoolCapacity;
std::uint32_t g_initialParticleCount = kInitialParticleCount;

void seedParticles() {
    for (std::uint32_t i = 0; i < g_initialParticleCount; ++i) {
        const vec3 pos = IRMath::randomVec(vec3(-kSpawnExtent), vec3(kSpawnExtent));
        const vec3 vel = IRMath::randomVec(vec3(-kVelocityRange), vec3(kVelocityRange));
        const Color color = IRMath::randomColor();
        IRPrefab::GpuParticles::spawn(pos, vel, kLifetimeSeconds, color);
    }
}

void seedReferenceFixtureParticle() {
    IRPrefab::GpuParticles::spawn(
        kFixtureParticlePosition,
        vec3(0.0f),
        kFixtureLifetimeSeconds,
        kFixtureParticleColor
    );
    IRPrefab::GpuParticles::spawn(
        kFixtureExpiredPosition,
        vec3(0.0f),
        0.001f,
        Color{32, 220, 255, 255}
    );
    IRPrefab::GpuParticles::spawn(
        kFixtureMovingPosition,
        vec3(100000.0f, 0.0f, 0.0f),
        kFixtureLifetimeSeconds,
        Color{160, 255, 48, 255}
    );
}

void configureCanvas() {
    const IREntity::EntityId mainCanvas = IRRender::getActiveCanvasEntity();
    IREntity::setComponent(mainCanvas, C_TrixelCanvasRenderBehavior{});
    IREntity::setComponent(mainCanvas, C_GPUParticlePool{g_particleCapacity});
}

// Continuous-emitter spawner registered ahead of UPDATE_GPU_PARTICLES.
// One pool-iterating system that calls writeSlot N times per frame —
// every call is appended to the pool's pending list and flushed by
// UPDATE_GPU_PARTICLES as a single contiguous-run subData (the common
// case for sequential indices from `reserveSlot()`).
IRSystem::SystemId createContinuousSpawnerSystem(int spawnsPerFrame) {
    return IRSystem::createSystem<C_GPUParticlePool>(
        "GpuParticleContinuousSpawn",
        [spawnsPerFrame](C_GPUParticlePool &pool) {
            for (int i = 0; i < spawnsPerFrame; ++i) {
                const std::uint32_t slot = pool.reserveSlot();
                if (slot == C_GPUParticlePool::kInvalidSlot) {
                    return;
                }
                const vec3 pos = IRMath::randomVec(vec3(-kSpawnExtent), vec3(kSpawnExtent));
                const vec3 vel = IRMath::randomVec(vec3(-kVelocityRange), vec3(kVelocityRange));
                const Color color = IRMath::randomColor();
                pool.writeSlot(
                    slot,
                    IRRender::GpuParticle{pos, kLifetimeSeconds, vel, color.toPackedRGBA()}
                );
            }
        }
    );
}

} // namespace

void initSystems();
void initCommands();
void initEntities();

int main(int argc, char **argv) {
    // Register the custom flag on the engine-owned parser before init, which
    // runs the single strict parse (engine-common + this) — see engine/CLAUDE.md
    // "CLI args go through IRArgs".
    IREngine::args().integer(
        "--spawns-per-frame",
        "Continuous emitter: particles spawned per frame (T-159)",
        0
    );
    IREngine::args().integer(
        "--particles",
        "Particle-pool size and number of long-lived particles to seed (> 0)",
        0
    );
    IREngine::args().flag(
        "--reference-fixture",
        "Render-reference fixture: one stationary fixed-colour particle instead of the "
        "random field"
    );

    IR_LOG_INFO("Starting creation: gpu_particles");
    IREngine::init(argc, argv);
    g_autoWarmupFrames = IREngine::args().autoScreenshotWarmupFrames();
    const int spawnsPerFrame = IREngine::args().getInt("--spawns-per-frame");
    g_spawnsPerFrame = spawnsPerFrame < 0 ? 0 : spawnsPerFrame;
    if (IREngine::args().wasProvided("--particles")) {
        const int particles = IREngine::args().getInt("--particles");
        if (particles < 1) {
            IR_LOG_ERROR("--particles must be greater than zero");
            return 2;
        }
        g_particleCapacity = static_cast<std::uint32_t>(particles);
        g_initialParticleCount = g_particleCapacity;
    }

    initSystems();
    initCommands();
    initEntities();

    IRRender::setCameraPosition2DIso(vec2(0.0f, 0.0f));
    IRRender::setCameraZoom(1.0f);

    IREngine::gameLoop();
    return 0;
}

void initSystems() {
    std::list<IRSystem::SystemId> renderPipeline = IRPrefab::Camera::standardControlSystems();
    renderPipeline.insert(
        renderPipeline.end(),
        {
            IRSystem::createSystem<IRSystem::VOXEL_TO_TRIXEL_STAGE_1>(),
            IRSystem::createSystem<IRSystem::SHAPES_TO_TRIXEL>(),
        }
    );
    if (g_spawnsPerFrame > 0) {
        // Insert spawner ahead of UPDATE_GPU_PARTICLES so its writes land
        // in the same-frame pending-list flush.
        renderPipeline.push_back(createContinuousSpawnerSystem(g_spawnsPerFrame));
    }
    renderPipeline.push_back(IRSystem::createSystem<IRSystem::UPDATE_GPU_PARTICLES>());
    renderPipeline.push_back(IRSystem::createSystem<IRSystem::RENDER_GPU_PARTICLES_TO_TRIXEL>());
    renderPipeline.splice(renderPipeline.end(), IRPrefab::Pipeline::present());

    IRVideo::appendAutoScreenshotIfRequested(renderPipeline, g_autoWarmupFrames, kShots);

    IRSystem::registerPipeline(IRTime::Events::RENDER, renderPipeline);
}

void initCommands() {
    IRPrefab::Camera::registerStandardKeyboardCommands();
    IRCommand::registerCaptureCommands();
}

void initEntities() {
    configureCanvas();
    if (IREngine::args().getFlag("--reference-fixture")) {
        seedReferenceFixtureParticle();
        return;
    }
    seedParticles();
}
