// day_cycle — visual proof-out of the sim-clock substrate.
//
// This is the runnable counterpart to the 23 gtests in `test/time/`: it wires
// the three sim-clock systems into a real UPDATE pipeline alongside the render
// pipeline, creates a generic `C_Cycle("day")`, and drives the global sun
// direction / intensity / sky tint each frame off `IRSim::cycleFraction("day")`
// — the "load-bearing continuous primitive for time-driven values" the service
// header advertises. Watch the shadows sweep and the sky warm at dawn/dusk.
//
// What it demonstrates that the unit tests cannot:
//   1. Real pipeline registration + ordering (SIM_CLOCK_ADVANCE first, then
//      CYCLE_BOUNDARY_DETECT / TIMER_FIRE) inside a live UPDATE+RENDER loop —
//      the one piece the tests stub by hand-registering a bare SystemManager.
//   2. cycleFraction → sun angle, end to end through the lighting passes.
//   3. The discrete boundary + timer events firing alongside the continuous
//      query (logged on the tick they cross).
//
// The viewer pauses the day or changes its speed through the sim clock: the
// PAUSE TIME command and the `Paused` / `Time scale` settings.
//
// The render references are structural gates: the sun position depends on how
// many updates ran before a capture, so there is no stable per-pixel image.

#include <irreden/ir_engine.hpp>
#include <irreden/ir_entity.hpp>
#include <irreden/ir_input.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_profile.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_time.hpp>
#include <irreden/ir_video.hpp>
#include <irreden/ir_window.hpp>

#include <irreden/render/camera.hpp>
#include <irreden/render/camera_controls.hpp>
#include <irreden/render/hover_help.hpp>
#include <irreden/render/pipeline_suite_present.hpp>
#include <irreden/render/pipeline_suite_voxel_update.hpp>
#include <irreden/render/pipeline_suite_world_render.hpp>
#include <irreden/render/presentation.hpp>

// Sim-clock substrate.
#include <irreden/common/sim_clock.hpp>
#include <irreden/update/systems/system_cycle_boundary_detect.hpp>
#include <irreden/update/systems/system_sim_clock_advance.hpp>
#include <irreden/update/systems/system_timer_fire.hpp>

// Scene components.
#include <irreden/common/command_suite_capture.hpp>
#include <irreden/common/settings_registry.hpp>
#include <irreden/entity/components/component_local_transform.hpp>
#include <irreden/voxel/components/component_voxel_set.hpp>

// Scene systems.
#include <irreden/render/systems/system_render_velocity_2d_iso.hpp>
#include <irreden/render/systems/system_screen_text.hpp>
#include <irreden/render/systems/system_shapes_to_trixel.hpp>
#include <irreden/render/systems/system_text_to_trixel.hpp>

#include <list>

using namespace IRComponents;
using IRMath::vec2;
using IRMath::vec3;

namespace {

// One in-game day spans 1200 sim ticks; the cycle is phase-offset by half a
// period so the sim starts at local noon (a bright frame for the warmup
// screenshot) and animates toward dusk from there.
constexpr std::uint64_t kDayPeriodTicks = 1200;
constexpr std::uint64_t kNoonPhaseOffset = kDayPeriodTicks / 2;
// A recurring marker every quarter-day, just to exercise TIMER_FIRE in a real
// pipeline next to the cycle.
constexpr std::uint64_t kQuarterDayTicks = kDayPeriodTicks / 4;

constexpr IRVideo::AutoScreenshotShot kDefaultView{2.0f, vec2(0, 0), 0.0f, "default_view"};
constexpr IRVideo::AutoScreenshotShot kShots[] = {
    {2.0f, vec2(0, 0), 0.0f, "day_noon_zoom2"},
    {4.0f, vec2(0, 0), 0.0f, "day_noon_zoom4"},
    kDefaultView,
};

constexpr float kMinTimeScale = 0.25f;
constexpr float kMaxTimeScale = 8.0f;

constexpr IRInput::KeyMouseButtons kPauseKey = IRInput::kKeyButtonSpace;

int g_autoWarmupFrames = 0;
bool g_pauseTapPending = false;
float g_resumeTimeScale = 1.0f;

void setDayPaused(bool paused) {
    if (paused == IRSim::isPaused()) {
        return;
    }
    if (paused) {
        g_resumeTimeScale = IRSim::timeScale();
        IRSim::pause();
    } else {
        IRSim::setTimeScale(g_resumeTimeScale);
    }
}

// Space is also the held modifier of the Space + left-drag camera pan, so a press
// only arms the toggle: a left click before the release makes it a pan, and a
// release without one is a tap. Commands dispatch before the UPDATE pipeline, so
// a press and release seen in one tick still toggles.
void resolvePauseTap() {
    if (!g_pauseTapPending) {
        return;
    }
    if (IRInput::checkKeyMouseButton(IRInput::kMouseButtonLeft, IRInput::PRESSED)) {
        g_pauseTapPending = false;
        return;
    }
    if (IRInput::checkKeyMouseButton(kPauseKey, IRInput::RELEASED)) {
        g_pauseTapPending = false;
        setDayPaused(!IRSim::isPaused());
    }
}

// The settings slider clamps what it reads into its range and writes the result
// back, so reporting a paused clock's 0 would restart it. A paused clock reports
// the remembered rate.
float sliderTimeScale() {
    return IRSim::isPaused() ? g_resumeTimeScale : IRSim::timeScale();
}

// Reads the continuous day fraction and steers the global sun + sky. This is
// the demo's whole point: every visible lighting cue below is a pure function
// of IRSim::cycleFraction("day"), which freezes on pause and scales with
// timeScale because it rides the sim clock rather than wall-clock time.
void driveSunFromDayCycle() {
    const float t = IRSim::cycleFraction("day"); // [0, 1)
    const float dayAngle = t * IRMath::kTwoPi;

    // sunHeight: +1 at noon (t=0.5), -1 at midnight (t=0/1). Azimuth sweeps a
    // full turn over the day so shadows rotate as well as lengthen.
    const float sunHeight = -IRMath::cos(dayAngle);
    const float horizontal = IRMath::sqrt(IRMath::max(0.0f, 1.0f - sunHeight * sunHeight));
    const vec3 sunDir = IRMath::normalize(vec3(
        horizontal * IRMath::cos(dayAngle),
        horizontal * IRMath::sin(dayAngle),
        -IRMath::max(sunHeight, 0.05f) // keep a slight downward bias at night
    ));
    IRRender::setSunDirection(sunDir);

    const float daylight = IRMath::clamp(sunHeight, 0.0f, 1.0f);
    IRRender::setSunIntensity(0.15f + 1.1f * daylight);
    IRRender::setSunAmbient(0.12f + 0.33f * daylight);

    // Warm the sky toward orange when the sun grazes the horizon (dawn/dusk),
    // cool blue at noon, and dim it toward night.
    const float warmth = IRMath::clamp(1.0f - IRMath::abs(sunHeight), 0.0f, 1.0f);
    const vec3 daySky(0.45f, 0.62f, 0.95f);
    const vec3 duskSky(0.95f, 0.55f, 0.30f);
    const vec3 sky = daySky * (1.0f - warmth) + duskSky * warmth;
    IRRender::setSkyColor(sky * (0.2f + 0.8f * daylight));

    // Discrete events ride alongside the continuous query, polled the tick the
    // detector raised them (the events-as-components model).
    if (IRSim::cycleBoundaryCrossed("day")) {
        IR_LOG_INFO("[day_cycle] dawn of day {}", IRSim::cycleNumber("day"));
    }
    if (IRSim::timerFired("quarter")) {
        IR_LOG_INFO("[day_cycle] quarter-day marker (sim tick {})", IRSim::tick());
    }
}

} // namespace

void initSystems();
void initCommands();
void initEntities();

int main(int argc, char **argv) {
    IR_LOG_INFO("Starting creation: day_cycle");
    IREngine::init(argc, argv);
    g_autoWarmupFrames = IREngine::args().autoScreenshotWarmupFrames();
    initSystems();
    initCommands();
    initEntities();
    IRPrefab::Presentation::applyDefaultView(kDefaultView);
    IREngine::gameLoop();
    return 0;
}

void initSystems() {
    // The pause tap settles before the clock advances. The sim-clock systems come
    // next so CYCLE_BOUNDARY_DETECT / TIMER_FIRE observe the freshly advanced tick
    // the same frame; the voxel / transform systems follow.
    std::list<IRSystem::SystemId> updatePipeline = {
        IRSystem::createFrameSystem("DayCyclePauseTap", resolvePauseTap),
        IRSystem::createSystem<IRSystem::SIM_CLOCK_ADVANCE>(),
        IRSystem::createSystem<IRSystem::CYCLE_BOUNDARY_DETECT>(),
        IRSystem::createSystem<IRSystem::TIMER_FIRE>(),
    };
    updatePipeline.splice(updatePipeline.end(), IRPrefab::Pipeline::voxelUpdate());
    IRSystem::registerPipeline(IRTime::Events::UPDATE, updatePipeline);
    IRSystem::registerPipeline(IRTime::Events::INPUT, IRPrefab::Presentation::inputSystems());

    std::list<IRSystem::SystemId> renderPipeline = IRPrefab::Camera::standardControlSystems();
    renderPipeline.push_back(IRSystem::createSystem<IRSystem::RENDERING_VELOCITY_2D_ISO>());
    renderPipeline.splice(
        renderPipeline.end(),
        IRPrefab::Pipeline::worldRender({IRPrefab::Pipeline::stage<IRSystem::SHAPES_TO_TRIXEL>()})
    );
    // TEXT_TO_TRIXEL owns the text resources the presentation overlays batch into.
    renderPipeline.push_back(IRSystem::createSystem<IRSystem::TEXT_TO_TRIXEL>());
    renderPipeline.splice(renderPipeline.end(), IRPrefab::Presentation::renderSystems());
    renderPipeline.splice(
        renderPipeline.end(),
        IRPrefab::Pipeline::present({
            .with_ = {IRPrefab::Pipeline::stage<IRSystem::SCREEN_TEXT>()},
        })
    );

    // Runs first so the lighting passes pick up the new sun.
    renderPipeline.push_front(IRSystem::createFrameSystem("DayCycleSunTick", driveSunFromDayCycle));

    IRVideo::appendAutoScreenshotIfRequested(renderPipeline, g_autoWarmupFrames, kShots);
    IRPrefab::Presentation::appendProbeIfRequested(renderPipeline);

    IRSystem::registerPipeline(IRTime::Events::RENDER, renderPipeline);
}

void initCommands() {
    IRPrefab::Settings::registerBool(
        "Paused",
        [] { return IRSim::isPaused(); },
        setDayPaused,
        "Hold the sun where it is"
    );
    IRPrefab::Settings::registerFloat(
        "Time scale",
        kMinTimeScale,
        kMaxTimeScale,
        sliderTimeScale,
        IRSim::setTimeScale,
        "How fast the day passes; 1 is a 20-second day"
    );

    IRCommand::createCommand(
        IRInput::KEY_MOUSE,
        IRInput::PRESSED,
        kPauseKey,
        [] { g_pauseTapPending = true; },
        IRInput::kModifierNone,
        IRInput::kModifierNone,
        "PAUSE TIME",
        "Pause or resume the day"
    );
    IRPrefab::Camera::registerStandardKeyboardCommands({.omit_ = {IRCommand::CLOSE_WINDOW}});
    IRCommand::registerCaptureCommands();
    IRPrefab::Presentation::registerCommands();
}

void initEntities() {
    IRRender::setSunShadowsEnabled(true);
    IRRender::setAOEnabled(true);

    // A flat floor for shadows to fall on, plus a few solid cubes to cast them.
    // Named so the GROUND exemplar below can derive its stance from the floor
    // rather than hard-coding a magic z.
    constexpr float kFloorCenterZ = 6.0f;
    constexpr int kFloorThicknessZ = 2;
    // The floor is CENTER-anchored, so its body straddles its translation:
    // cells span kFloorCenterZ +/- thickness/2. Iso +Z is down, so the TOP
    // surface a standing entity rests on is the most-negative end.
    constexpr float kFloorTopSurfaceZ = kFloorCenterZ - kFloorThicknessZ * 0.5f;

    const IREntity::EntityId floor = IREntity::createEntity(
        C_LocalTransform{vec3{0.0f, 0.0f, kFloorCenterZ}},
        C_VoxelSetNew{
            IRMath::ivec3{48, 48, kFloorThicknessZ},
            IRMath::Color{140, 140, 150, 255},
            true
        }
    );
    IRPrefab::HoverHelp::set(floor, "Ground slab. Its shading follows the sun.");
    constexpr const char *kCubeHelp =
        "Cube. Its shadow sweeps across the ground as the day passes.";
    const IRMath::Color cubeColors[] = {
        IRMath::Color{200, 120, 90, 255},
        IRMath::Color{110, 190, 210, 255},
        IRMath::Color{210, 200, 110, 255},
    };
    // Controls: authored exactly as before this change — CENTER-anchored at
    // z = -4, so their 12-tall bodies span z in [-10, 2] and hang 3 units
    // clear of the floor's top face. Their transforms are untouched, which is
    // what makes the exemplar's difference attributable.
    for (int i : {0, 2}) {
        const IREntity::EntityId cube = IREntity::createEntity(
            C_LocalTransform{
                vec3{static_cast<float>(i * 12 - 12), static_cast<float>(i * 8 - 8), -4.0f}
            },
            C_VoxelSetNew{IRMath::ivec3{6, 6, 12}, cubeColors[i], true}
        );
        IRPrefab::HoverHelp::set(cube, kCubeHelp);
        // The front cube: it hides the base of the center cube, which is where
        // the help probe would aim for that one.
        if (i == 0) {
            IRPrefab::HoverHelp::setProbeTarget(cube);
        }
    }
    // GROUND exemplar. Its translation IS the floor's top surface, with
    // no half-height term: a GROUND-anchored body's ground-contact face sits
    // exactly at translation.z for every size, so "stand this on the floor"
    // is spelled `translation.z = kFloorTopSurfaceZ` and nothing else. The two
    // control cubes above still carry the hand-computed z the CENTER anchor
    // forces, and still float — that gap is the demonstration.
    const IREntity::EntityId centerCube = IREntity::createEntity(
        C_LocalTransform{vec3{0.0f, 0.0f, kFloorTopSurfaceZ}},
        C_VoxelSetNew{IRMath::ivec3{6, 6, 12}, cubeColors[1], EntityAnchor::GROUND}
    );
    IRPrefab::HoverHelp::set(centerCube, kCubeHelp);

    // Materialize the sim clock singleton, then the generic day cycle + a
    // quarter-day recurring timer. cycleFraction("day") starts at 0.5 (noon)
    // thanks to the half-period phase offset.
    IRSim::clock();
    IRSim::createCycle("day", kDayPeriodTicks, kNoonPhaseOffset);
    IRSim::createTimer("quarter", IRSim::tick() + kQuarterDayTicks, kQuarterDayTicks);
}
