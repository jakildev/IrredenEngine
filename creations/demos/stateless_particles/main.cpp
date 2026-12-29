#include <irreden/ir_engine.hpp>
#include <irreden/ir_entity.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_video.hpp>
#include <irreden/ir_window.hpp>
#include <irreden/math/random.hpp>

#include <irreden/render/components/component_stateless_particle_emitters.hpp>

#include <irreden/render/camera_controls.hpp>
#include <irreden/render/pipeline_suite_present.hpp>
#include <irreden/render/pipeline_suite_world_render.hpp>
#include <irreden/render/presentation.hpp>
#include <irreden/render/systems/system_render_stateless_particles_to_trixel.hpp>
#include <irreden/render/systems/system_screen_text.hpp>
#include <irreden/render/systems/system_shapes_to_trixel.hpp>
#include <irreden/render/systems/system_text_to_trixel.hpp>

#include <irreden/common/command_suite_capture.hpp>
#include <irreden/common/settings_registry.hpp>

#include <cstdint>
#include <list>

using namespace IRComponents;
using namespace IRMath;
using namespace IRRender;

namespace {

constexpr std::uint32_t kEmitterCount = 64u;
constexpr std::uint32_t kParticlesPerEmitter = 64u;
// Field sized so the iso footprint (±2·extent in iso x, ±4·extent in iso y at
// peak particle altitude) fills most of the canvas at zoom=1. Engine clamps
// camera zoom to [1, 64], so there is no true zoom-out — the lowest valid
// zoom needs a field big enough to look populated on its own.
constexpr float kFieldHalfExtent = 160.0f;
constexpr float kBaseLifetimeSeconds = 4.0f;
constexpr float kBaseUpwardVelocity = 6.0f; // voxels/sec along -Z (visually up)
constexpr float kGravityZ = 4.0f;           // pulls particles back down (+Z is down)
constexpr float kVelocityJitter = 3.0f;
constexpr float kPositionJitter = 2.0f;

// Render-reference fixture: one emitter of one particle with no velocity,
// gravity or jitter holds a time-independent position and is the kernel's
// only writer, so its pixels depend on neither the render clock nor which of
// two same-depth writers stores colour last. The off-lattice position rounds
// differently when scaled before rounding than after, so a subdivided raster
// shows whether placement scales the position first.
constexpr vec3 kFixtureParticlePosition = vec3(1.3f, -0.7f, 0.3f);
constexpr Color kFixtureParticleColor = Color{255, 96, 32, 255};

constexpr IRVideo::AutoScreenshotShot kDefaultView{1.0f, vec2(0, 0), 0.0f, "default_view"};
constexpr IRVideo::AutoScreenshotShot kShots[] = {
    {1.0f, vec2(0, 0), 0.0f, "zoom1_origin"},
    {2.0f, vec2(0, 0), 0.0f, "zoom2_origin"},
    {4.0f, vec2(0, 0), 0.0f, "zoom4_origin"},
    {8.0f, vec2(0, 0), 0.0f, "zoom8_origin"},
    kDefaultView,
};

C_StatelessParticleEmitters &canvasEmitters(IREntity::EntityId canvas) {
    return IREntity::getComponent<C_StatelessParticleEmitters>(canvas);
}

void updateEmitters(IREntity::EntityId canvas, auto edit) {
    auto &emitters = canvasEmitters(canvas);
    for (std::uint32_t i = 0; i < emitters.emitterCount(); ++i) {
        auto emitter = emitters.emitters_[i];
        edit(emitter);
        emitters.replaceEmitter(i, emitter);
    }
}

void registerFountainSettings(IREntity::EntityId canvas) {
    IRPrefab::Settings::registerFloat(
        "Gravity",
        0.0f,
        12.0f,
        [canvas] { return canvasEmitters(canvas).emitters_.front().gravity_.z; },
        [canvas](float gravity) {
            updateEmitters(canvas, [gravity](auto &emitter) { emitter.gravity_.z = gravity; });
        },
        "Downward pull on every particle, in voxels per second squared"
    );
    IRPrefab::Settings::registerFloat(
        "Launch speed",
        2.0f,
        12.0f,
        [canvas] { return -canvasEmitters(canvas).emitters_.front().baseVelocity_.z; },
        [canvas](float speed) {
            updateEmitters(canvas, [speed](auto &emitter) { emitter.baseVelocity_.z = -speed; });
        },
        "Upward speed of a new particle, in voxels per second"
    );
}

void configureCanvas() {
    IREntity::setComponent(IRRender::getActiveCanvasEntity(), C_StatelessParticleEmitters{});
}

void configureLighting() {
    // Match lighting_demo_scene.hpp's slight off-axis sun pose so face
    // ordering reads Z > X > Y on visible voxel diamonds. The dot-product
    // lambert is positive on all three visible iso faces (-X, -Y, -Z
    // outward normals), so each face takes a distinct shade rather than
    // collapsing to flat top-light.
    IRRender::setSunDirection(vec3(-0.3f, -0.2f, -0.93f));
    IRRender::setSunIntensity(1.0f);
    IRRender::setSunAmbient(0.4f);
    IRRender::setSunShadowsEnabled(true);
    IRRender::setAOEnabled(true);
}

void seedEmitters() {
    auto &emitters = canvasEmitters(IRRender::getActiveCanvasEntity());

    for (std::uint32_t i = 0; i < kEmitterCount; ++i) {
        GpuParticleEmitter e{};
        e.origin_ = IRMath::randomVec(
            vec3(-kFieldHalfExtent, -kFieldHalfExtent, 0.0f),
            vec3(kFieldHalfExtent, kFieldHalfExtent, 0.0f)
        );
        // baseVelocity points "up" in iso (= -Z in world). Each emitter gets
        // an independent jittered velocity so the spray fans visibly.
        e.baseVelocity_ = vec3(0.0f, 0.0f, -kBaseUpwardVelocity);
        e.gravity_ = vec3(0.0f, 0.0f, kGravityZ);
        e.positionJitter_ = vec3(kPositionJitter, kPositionJitter, kPositionJitter);
        e.velocityJitter_ = vec3(kVelocityJitter, kVelocityJitter, kVelocityJitter);
        e.baseLifetimeSeconds_ = kBaseLifetimeSeconds;
        // spawnRate = particlesPerEmitter / baseLifetime so the staggered
        // phase offsets fully cover the lifetime: subIndex (0..N-1) maps to
        // spawnOffset (0..lifetime), keeping every emitter steady-state.
        e.spawnRate_ = static_cast<float>(kParticlesPerEmitter) / kBaseLifetimeSeconds;
        e.baseColorPacked_ = IRMath::randomColor().toPackedRGBA();
        e.emitterFlags_ = 0u;
        e.particlesPerEmitter_ = kParticlesPerEmitter;
        emitters.addEmitter(e);
    }
}

void seedReferenceFixtureEmitter() {
    auto &emitters = canvasEmitters(IRRender::getActiveCanvasEntity());

    GpuParticleEmitter e{};
    e.origin_ = kFixtureParticlePosition;
    e.baseColorPacked_ = kFixtureParticleColor.toPackedRGBA();
    e.particlesPerEmitter_ = 1u;
    emitters.addEmitter(e);
}

} // namespace

void initSystems();
void initCommands();
void initEntities();

int main(int argc, char **argv) {
    IREngine::args().flag(
        "--reference-fixture",
        "Render-reference fixture: one stationary fixed-colour particle instead of the "
        "emitter field"
    );

    IR_LOG_INFO("Starting creation: stateless_particles");
    IREngine::init(argc, argv);

    initSystems();
    initCommands();
    initEntities();

    IRPrefab::Presentation::applyDefaultView(kDefaultView);

    IREngine::gameLoop();
    return 0;
}

void initSystems() {
    IRSystem::registerPipeline(IRTime::Events::INPUT, IRPrefab::Presentation::inputSystems());

    std::list<IRSystem::SystemId> renderPipeline = IRPrefab::Camera::standardControlSystems();
    renderPipeline.splice(
        renderPipeline.end(),
        IRPrefab::Pipeline::worldRender({
            IRPrefab::Pipeline::stage<IRSystem::SHAPES_TO_TRIXEL>(),
            IRPrefab::Pipeline::stage<IRSystem::RENDER_STATELESS_PARTICLES_TO_TRIXEL>(),
        })
    );
    renderPipeline.push_back(IRSystem::createSystem<IRSystem::TEXT_TO_TRIXEL>());
    renderPipeline.splice(renderPipeline.end(), IRPrefab::Presentation::renderSystems());
    renderPipeline.splice(
        renderPipeline.end(),
        IRPrefab::Pipeline::present({.with_ = {IRPrefab::Pipeline::stage<IRSystem::SCREEN_TEXT>()}})
    );

    IREngine::appendCaptureSystems(renderPipeline, kShots);
    IRPrefab::Presentation::appendProbeIfRequested(renderPipeline);

    IRSystem::registerPipeline(IRTime::Events::RENDER, renderPipeline);
}

void initCommands() {
    IRPrefab::Camera::registerStandardKeyboardCommands({.omit_ = {IRCommand::CLOSE_WINDOW}});
    IRCommand::registerCaptureCommands();
    IRPrefab::Presentation::registerCommands();
}

void initEntities() {
    configureCanvas();
    configureLighting();
    if (IREngine::args().getFlag("--reference-fixture")) {
        seedReferenceFixtureEmitter();
        return;
    }
    seedEmitters();
    registerFountainSettings(IRRender::getActiveCanvasEntity());
}
