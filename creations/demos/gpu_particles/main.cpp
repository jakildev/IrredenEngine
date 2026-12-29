#include <irreden/ir_engine.hpp>
#include <irreden/ir_entity.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_time.hpp>
#include <irreden/ir_video.hpp>
#include <irreden/ir_window.hpp>
#include <irreden/math/random.hpp>

#include <irreden/render/components/component_gpu_particle_pool.hpp>
#include <irreden/render/components/component_triangle_canvas_textures.hpp>
#include <irreden/render/components/component_trixel_canvas_render_behavior.hpp>
#include <irreden/render/gpu_particles.hpp>

#include <irreden/render/camera_controls.hpp>
#include <irreden/render/pipeline_suite_present.hpp>
#include <irreden/render/pipeline_suite_unlit_world.hpp>
#include <irreden/render/presentation.hpp>
#include <irreden/render/systems/system_render_gpu_particles_to_trixel.hpp>
#include <irreden/render/systems/system_screen_text.hpp>
#include <irreden/render/systems/system_shapes_to_trixel.hpp>
#include <irreden/render/systems/system_text_to_trixel.hpp>
#include <irreden/render/systems/system_update_gpu_particles.hpp>

#include <irreden/common/command_suite_capture.hpp>
#include <irreden/common/settings_registry.hpp>

#include <array>
#include <cstdint>
#include <list>

using namespace IRComponents;
using namespace IRMath;

namespace {

constexpr std::array<std::uint32_t, 3> kBurstCounts{256, 1024, 4096};
constexpr int kDefaultBurstCountIndex = 1;
constexpr float kSpawnExtent = 24.0f;  // half-extent of the spawn cube (voxels)
constexpr float kVelocityRange = 6.0f; // ± voxels/second
constexpr float kDefaultBurstLifetime = 8.0f;
static_assert(kBurstCounts.back() <= IRRender::kGpuParticlePoolCapacity);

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

constexpr IRVideo::AutoScreenshotShot kDefaultView{1.0f, vec2(0, 0), 0.0f, "default_view"};
constexpr IRVideo::AutoScreenshotShot kShots[] = {
    {0.5f, vec2(0, 0), 0.0f, "fit_field"},
    {1.0f, vec2(0, 0), 0.0f, "zoom1_origin"},
    {2.0f, vec2(0, 0), 0.0f, "zoom2_origin"},
    kDefaultView,
};

int g_autoWarmupFrames = 0;
std::uint32_t g_particleCapacity = IRRender::kGpuParticlePoolCapacity;
int g_burstCountIndex = kDefaultBurstCountIndex;
float g_burstLifetime = kDefaultBurstLifetime;

void seedParticles(std::uint32_t count, float lifetime) {
    for (std::uint32_t i = 0; i < count; ++i) {
        const vec3 pos = IRMath::randomVec(vec3(-kSpawnExtent), vec3(kSpawnExtent));
        const vec3 vel = IRMath::randomVec(vec3(-kVelocityRange), vec3(kVelocityRange));
        const Color color = IRMath::randomColor();
        IRPrefab::GpuParticles::spawn(pos, vel, lifetime, color);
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

} // namespace

void initSystems(bool repeatBursts);
void initCommands(bool repeatBursts);
void initEntities(bool referenceFixture, bool particleOverride);

int main(int argc, char **argv) {
    // Register the custom flag on the engine-owned parser before init, which
    // runs the single strict parse (engine-common + this) — see engine/CLAUDE.md
    // "CLI args go through IRArgs".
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
    const bool particleOverride = IREngine::args().wasProvided("--particles");
    const bool referenceFixture = IREngine::args().getFlag("--reference-fixture");
    const bool repeatBursts = !particleOverride && !referenceFixture;
    if (particleOverride) {
        const int particles = IREngine::args().getInt("--particles");
        if (particles < 1) {
            IR_LOG_ERROR("--particles must be greater than zero");
            return 2;
        }
        g_particleCapacity = static_cast<std::uint32_t>(particles);
    }

    initSystems(repeatBursts);
    initCommands(repeatBursts);
    initEntities(referenceFixture, particleOverride);

    IRPrefab::Presentation::applyDefaultView(kDefaultView);

    IREngine::gameLoop();
    return 0;
}

void initSystems(bool repeatBursts) {
    if (repeatBursts) {
        IRSystem::registerPipeline(IRTime::Events::INPUT, IRPrefab::Presentation::inputSystems());
    }
    std::list<IRSystem::SystemId> renderPipeline = IRPrefab::Camera::standardControlSystems();
    renderPipeline.splice(
        renderPipeline.end(),
        IRPrefab::Pipeline::unlitWorld(
            {.with_ = {IRPrefab::Pipeline::stage<IRSystem::SHAPES_TO_TRIXEL>()}}
        )
    );
    if (repeatBursts) {
        renderPipeline.push_back(
            IRSystem::createFrameSystem(
                "GpuParticleBurst",
                [remaining = static_cast<double>(kDefaultBurstLifetime)]() mutable {
                    const double delta = IRTime::deltaTime(IRTime::Events::RENDER);
                    remaining -= delta;
                    if (remaining > 0.0) {
                        return;
                    }
                    IRPrefab::GpuParticles::clearAll();
                    seedParticles(kBurstCounts[g_burstCountIndex], g_burstLifetime);
                    // The new particles also age during this frame's GPU update.
                    remaining = g_burstLifetime - delta;
                }
            )
        );
    }
    renderPipeline.push_back(IRSystem::createSystem<IRSystem::UPDATE_GPU_PARTICLES>());
    renderPipeline.push_back(IRSystem::createSystem<IRSystem::RENDER_GPU_PARTICLES_TO_TRIXEL>());
    IRPrefab::Pipeline::StageOptions presentOptions;
    if (repeatBursts) {
        renderPipeline.push_back(IRSystem::createSystem<IRSystem::TEXT_TO_TRIXEL>());
        renderPipeline.splice(renderPipeline.end(), IRPrefab::Presentation::renderSystems());
        presentOptions.with_ = {IRPrefab::Pipeline::stage<IRSystem::SCREEN_TEXT>()};
    }
    renderPipeline.splice(renderPipeline.end(), IRPrefab::Pipeline::present(presentOptions));

    IRVideo::appendAutoScreenshotIfRequested(renderPipeline, g_autoWarmupFrames, kShots);
    if (repeatBursts) {
        IRPrefab::Presentation::appendProbeIfRequested(renderPipeline);
    }

    IRSystem::registerPipeline(IRTime::Events::RENDER, renderPipeline);
}

void initCommands(bool repeatBursts) {
    IRCommand::registerCaptureCommands();
    if (!repeatBursts) {
        IRPrefab::Camera::registerStandardKeyboardCommands();
        return;
    }
    IRPrefab::Camera::registerStandardKeyboardCommands({.omit_ = {IRCommand::CLOSE_WINDOW}});
    IRPrefab::Settings::registerFloat(
        "Burst lifetime",
        2.0f,
        16.0f,
        [] { return g_burstLifetime; },
        [](float lifetime) { g_burstLifetime = lifetime; },
        "Seconds a burst lives before the next one replaces it"
    );
    IRPrefab::Settings::registerEnum(
        "Particles per burst",
        {"256", "1024", "4096"},
        [] { return g_burstCountIndex; },
        [](int index) { g_burstCountIndex = index; },
        "How many particles each burst spawns"
    );
    IRPrefab::Presentation::registerCommands();
}

void initEntities(bool referenceFixture, bool particleOverride) {
    configureCanvas();
    if (referenceFixture) {
        seedReferenceFixtureParticle();
        return;
    }
    if (particleOverride) {
        seedParticles(g_particleCapacity, kFixtureLifetimeSeconds);
        return;
    }
    seedParticles(kBurstCounts[kDefaultBurstCountIndex], kDefaultBurstLifetime);
}
