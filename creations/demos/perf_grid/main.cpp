#include <irreden/ir_args.hpp>
#include <irreden/ir_engine.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_entity.hpp>
#include <irreden/ir_script.hpp>
#include <irreden/ir_video.hpp>
#include <irreden/ir_window.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/ir_time.hpp>
#include <irreden/ir_constants.hpp>
#include <irreden/profile/scope_timer.hpp>
#include <irreden/render/camera.hpp>

// Components
#include <irreden/common/components/component_modifiers.hpp>
#include <irreden/common/components/component_name.hpp>
#include <irreden/common/components/component_local_transform.hpp>
#include <irreden/common/components/component_static_settings.hpp>
#include <irreden/common/static_residents.hpp>
#include <irreden/render/components/component_camera.hpp>
#include <irreden/render/components/component_canvas_ao_texture.hpp>
#include <irreden/render/components/component_canvas_fog_of_war.hpp>
#include <irreden/render/components/component_canvas_light_volume.hpp>
#include <irreden/render/components/component_fog_revealed.hpp>
#include <irreden/render/components/component_light_blocker.hpp>
#include <irreden/render/components/component_canvas_sun_shadow.hpp>
#include <irreden/render/sun_record_pool.hpp>
#include <irreden/render/sun_shadow_probe.hpp>
#include <irreden/render/components/component_light_source.hpp>
#include <irreden/render/components/component_per_axis_trixel_canvases.hpp>
#include <irreden/render/components/component_triangle_canvas_textures.hpp>
#include <irreden/render/components/component_trixel_canvas_render_behavior.hpp>
#include <irreden/update/components/component_periodic_idle.hpp>
#include <irreden/voxel/components/component_shape_descriptor.hpp>
#include <irreden/voxel/components/component_voxel_pool.hpp>
#include <irreden/voxel/components/component_voxel_set.hpp>

// Systems
#include <irreden/input/systems/system_input_key_mouse.hpp>
#include <irreden/render/fog_of_war.hpp>
#include <irreden/render/gpu_stage_timing.hpp>
#include <irreden/render/systems/system_bake_sun_shadow_map.hpp>
#include <irreden/render/systems/system_build_distance_hiz.hpp>
#include <irreden/render/systems/system_build_light_occlusion_grid.hpp>
#include <irreden/render/camera_controls.hpp>
#include <irreden/render/depth_probe.hpp>
#include <irreden/render/systems/system_compute_light_volume.hpp>
#include <irreden/render/systems/system_compute_sun_shadow.hpp>
#include <irreden/render/systems/system_compute_voxel_ao.hpp>
#include <irreden/render/systems/system_fog_to_trixel.hpp>
#include <irreden/render/fog_reveal_systems.hpp>
#include <irreden/render/systems/system_fog_los_build.hpp>
#include <irreden/render/systems/system_lighting_to_trixel.hpp>
#include <irreden/render/systems/system_perf_stats_overlay.hpp>
#include <irreden/render/systems/system_render_velocity_2d_iso.hpp>
#include <irreden/render/systems/system_framebuffer_to_screen.hpp>
#include <irreden/render/systems/system_gui_canvas_to_screen.hpp>
#include <irreden/render/systems/system_resolve_per_axis_screen_depth.hpp>
#include <irreden/render/systems/system_shapes_to_trixel.hpp>
#include <irreden/render/systems/system_text_to_trixel.hpp>
#include <irreden/render/systems/system_trixel_to_framebuffer.hpp>
#include <irreden/render/systems/system_voxel_to_trixel.hpp>
#include <irreden/common/systems/system_modifier_decay.hpp>
#include <irreden/update/systems/system_periodic_idle.hpp>
#include <irreden/update/systems/system_periodic_idle_position_offset.hpp>
#include <irreden/update/systems/system_propagate_transform.hpp>
#include <irreden/voxel/systems/system_update_voxel_set_children.hpp>

// Command suites
#include <irreden/common/command_suite_capture.hpp>

#include "perf_grid_state.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// IRPerfGrid stress test: voxel_set vs sdf share the same lattice (positions,
// colors, periodic-idle wave). They are *not* lighting-equivalent today:
// BUILD_LIGHT_OCCLUSION_GRID only walks the voxel pool; sdf mode never allocates
// pool voxels, so the occupancy bitfield stays empty and AO + GPU light
// propagation see no occluders. Expect sdf to look brighter / less creased
// than voxel_set until Phase 3 (AO via trixelDistances, SDF in LOS).
// See docs/perf/metal_perf_grid_baseline.md § "IRPerfGrid mode parity".

using namespace IRComponents;
using namespace IREntity;
using namespace IRMath;
using namespace PerfGridDemo;

namespace {

PerfGridState g_state;

constexpr IRVideo::AutoScreenshotShot kShots[] = {
    {0.5f, vec2(0, 0), 0.0f, "fit_grid"},
    {1.0f, vec2(0, 0), 0.0f, "zoom1_origin"},
    // Profiler-overlay regression shot — captures the perf_stats overlay
    // backing acceptance: future overlay-breaking diffs (font, layout,
    // CPU/GPU readout) trip the render-verify image compare.
    {0.5f, vec2(0, 0), 0.0f, "profiler_overlay"},
    // Rotated-zoom regression shots: at a non-cardinal residual yaw the
    // per-axis scatter path replaces the cardinal gather, and camera zoom
    // must still scale the on-screen content (not just shrink the cull
    // viewport). Voxels in zoom4_rot must render 4x larger than zoom1_rot.
    {1.0f, vec2(0, 0), 0.35f, "zoom1_rot"},
    {4.0f, vec2(0, 0), 0.35f, "zoom4_rot"},
    // Rotated-pan regression pair: the same camera offset at the same zoom,
    // cardinal vs rotated. The world content at screen center must match
    // (rotation pivots about the focus) — a rotated pan that drifts at the
    // wrong rate breaks this pairing.
    {4.0f, vec2(16, 8), 0.0f, "zoom4_pan"},
    {4.0f, vec2(16, 8), 0.35f, "zoom4_rot_pan"},
};

// Capture each new pose on its first rendered frame: small pans, zoom changes,
// a large jump, then a cardinal snap. A stale depth pyramid cannot pass this pair.
constexpr IRVideo::AutoScreenshotShot kOcclusionMotionShots[] = {
    {1.0f, vec2(0, 0), 0.0f, "motion_origin"},
    {1.0f, vec2(1, 0), 0.0f, "motion_pan1"},
    {1.0f, vec2(2, 1), 0.0f, "motion_pan2"},
    {2.0f, vec2(3, 1), 0.0f, "motion_zoom2"},
    {4.0f, vec2(4, 2), 0.0f, "motion_zoom4"},
    {4.0f, vec2(-96, 64), 0.0f, "motion_jump"},
    {4.0f, vec2(16, 8), 0.0f, "motion_return"},
    {4.0f, vec2(16, 8), IRMath::kHalfPi, "motion_snap90"},
    {4.0f, vec2(17, 9), IRMath::kHalfPi, "motion_pan90"},
    {2.0f, vec2(-24, -12), IRMath::kPi, "motion_snap180"},
    {1.0f, vec2(0, 0), 3.0f * IRMath::kHalfPi, "motion_snap270"},
    {1.0f, vec2(0, 0), 0.0f, "motion_snap0"},
};

// Gallery-mode shots (reduction harness): the same scene swept from
// cardinal through mid-quadrant residual yaws, plus a close-up on the contact
// pairs at screen center. Ordered by increasing yaw so consecutive shots stay
// a small lighting-convergence step apart (mirrors the yaw-ramp ordering).
constexpr IRVideo::AutoScreenshotShot kGalleryShots[] = {
    {4.0f, vec2(0, 0), 0.0f, "gal_yaw000"},
    {4.0f, vec2(0, 0), 0.35f, "gal_yaw020"},
    {4.0f, vec2(0, 0), 0.7f, "gal_yaw040"},
    {4.0f, vec2(0, 0), 1.2217f, "gal_yaw070"},
    {4.0f, vec2(0, 0), IRMath::kHalfPi, "gal_yaw090"},
    {8.0f, vec2(0, 0), 0.35f, "gal_pairs_zoom8_yaw020"},
    {8.0f, vec2(0, 0), 0.7f, "gal_pairs_zoom8_yaw040"},
};

// --yaw-ramp harness: the rotated-solidity validation set.
// Run with `--mode dense --yaw-ramp --auto-screenshot` (driven by
// scripts/dev/perf-grid-rotate-sweep). The original "uniform 36-step ramp"
// labelled its rows by `i/n*360` and could not tell which render path drew a
// pose, so a row called "cardinal" might secretly be a per-axis residual frame
// (a past misdiagnosis). This set fixes that with two tiers plus a measured
// per-pose render-path label:
//
//   * Cardinal-isolation tier — the four EXACT cardinals (0/90/180/270). At
//     residual≈0 the per-axis textures release, so these capture the
//     single-canvas cardinal path; the harness MEASURES that path per pose
//     (logRampPose) and scores coverage so "is the single-canvas path clean at
//     this cardinal?" is answered directly, not assumed.
//   * Near-cardinal residual tier — dense sampling APPROACHING 90/180/270
//     (±1..10°), where the per-axis face-alignment seams / coverage bands peak
//     These render through the per-axis path by design; the zoom pass
//     (small --grid-size + high --zoom + --yaw-ramp-crops) makes the fine seams
//     a measurable silhouette signal the whole-cube pass under-resolves.
//
// Each capture's render path (single-canvas vs per-axis) is MEASURED at the
// settled frame via the onCaptureFrame_ hook (logRampPose below) so a sweep row
// labelled "cardinal" is unambiguous. The vectors must outlive the game loop,
// so they live in g_state.yawRamp_.

struct RampPose {
    float yawRadians_;
    bool cardinal_;
    std::string label_;
};

// Both pose tables below start from the same four exact cardinals.
void pushCardinalPoses(std::vector<RampPose> &poses) {
    const float cardinals[4] = {0.0f, IRMath::kHalfPi, IRMath::kPi, 3.0f * IRMath::kHalfPi};
    const char *cardinalLabels[4] = {"card000", "card090", "card180", "card270"};
    for (int k = 0; k < 4; ++k) {
        poses.push_back({cardinals[k], true, cardinalLabels[k]});
    }
}

// Default --yaw-ramp table: the four exact cardinals plus a
// dense near-cardinal residual band (±1..10°), where the per-axis
// face-alignment seams peak.
std::vector<RampPose> buildNearCardinalPoses() {
    std::vector<RampPose> poses;
    pushCardinalPoses(poses);

    const int residualBases[3] = {90, 180, 270};
    const float offsetsDeg[8] = {-10.0f, -6.0f, -3.0f, -1.0f, 1.0f, 3.0f, 6.0f, 10.0f};
    for (int base : residualBases) {
        for (float off : offsetsDeg) {
            const float deg = static_cast<float>(base) + off;
            const float rad = deg * IRMath::kPi / 180.0f;
            const int absOff = static_cast<int>(IRMath::abs(off) + 0.5f);
            std::string label = "near" + std::to_string(base) + "_" + (off < 0.0f ? "m" : "p") +
                                (absOff < 10 ? "0" : "") + std::to_string(absOff);
            poses.push_back({rad, false, std::move(label)});
        }
    }
    return poses;
}

// --yaw-ramp-wave: wider-angle pose table for the --wave-freeze
// coset-collision sweep. The defect (per-cell wave positions colliding
// onto the same cardinal iso cell) isn't confined to the narrow near-cardinal
// band the default table samples — it shows up across the whole residual
// range — so this table covers quadrant-0 densely (5/10/20/30/40°) and
// spot-checks the other three quadrants at two representative offsets
// (10/30°) rather than repeating the full set four times over.
std::vector<RampPose> buildWaveSweepPoses() {
    std::vector<RampPose> poses;
    pushCardinalPoses(poses);

    const float quadrant0Deg[5] = {5.0f, 10.0f, 20.0f, 30.0f, 40.0f};
    for (float deg : quadrant0Deg) {
        const int rounded = static_cast<int>(deg + 0.5f);
        std::string label = "wave_q0_p" + (rounded < 10 ? std::string("0") : std::string("")) +
                            std::to_string(rounded);
        poses.push_back({deg * IRMath::kPi / 180.0f, false, std::move(label)});
    }

    const int quadrantBases[3] = {90, 180, 270};
    const char *quadrantNames[3] = {"q1", "q2", "q3"};
    const float matchedOffsetsDeg[2] = {10.0f, 30.0f};
    for (int qi = 0; qi < 3; ++qi) {
        for (float off : matchedOffsetsDeg) {
            const float deg = static_cast<float>(quadrantBases[qi]) + off;
            const int roundedOff = static_cast<int>(off + 0.5f);
            std::string label = "wave_" + std::string(quadrantNames[qi]) + "_p" +
                                (roundedOff < 10 ? std::string("0") : std::string("")) +
                                std::to_string(roundedOff);
            poses.push_back({deg * IRMath::kPi / 180.0f, false, std::move(label)});
        }
    }
    return poses;
}

void buildYawRampShots() {
    // Every pose uses the run's camera zoom — the sweep drives a wide
    // whole-cube coverage pass (default 0.8) and a tight small-cube zoom pass
    // (high --zoom + small --grid-size) through the same shot table.
    const float zoom = g_state.settings_.initialZoom_;

    std::vector<RampPose> poses =
        g_state.cliOverrides_.yawRampWave_ ? buildWaveSweepPoses() : buildNearCardinalPoses();

    // Order by yaw so consecutive shots are a small step apart, keeping the
    // iterative lighting (light volume / AO / sun-shadow) converged frame to
    // frame; a large jump captures it mid-converge and unlit faces read as
    // spurious "holes". Only the three region gaps (~70°) jump far — the
    // settle window absorbs them.
    std::sort(poses.begin(), poses.end(), [](const RampPose &a, const RampPose &b) {
        return a.yawRadians_ < b.yawRadians_;
    });

    const bool useCrops = g_state.cliOverrides_.yawRampCrops_;
    if (useCrops) {
        ivec2 fb{0, 0};
        IRWindow::getFramebufferSize(fb);
        const int cw = IRMath::max(1, fb.x / 2);
        const int ch = IRMath::max(1, fb.y / 2);
        g_state.yawRamp_.centerCrop_ = {(fb.x - cw) / 2, (fb.y - ch) / 2, cw, ch, "center"};
    }

    g_state.yawRamp_.labels_.clear();
    g_state.yawRamp_.labels_.reserve(poses.size());
    for (const RampPose &p : poses) {
        g_state.yawRamp_.labels_.push_back(p.label_);
    }

    g_state.yawRamp_.shots_.clear();
    g_state.yawRamp_.shots_.reserve(poses.size());
    for (std::size_t i = 0; i < poses.size(); ++i) {
        IRVideo::AutoScreenshotShot shot{};
        shot.zoom_ = zoom;
        shot.cameraIso_ = vec2(0, 0);
        shot.yawRadians_ = poses[i].yawRadians_;
        shot.label_ = g_state.yawRamp_.labels_[i].c_str();
        // Crops only on the residual-band poses (where the seams live) and only
        // when the zoom pass asked for them.
        if (useCrops && !poses[i].cardinal_) {
            shot.crops_ = &g_state.yawRamp_.centerCrop_;
            shot.numCrops_ = 1;
        }
        g_state.yawRamp_.shots_.push_back(shot);
    }
}

// onCaptureFrame_ hook: measure which render path actually drew this pose so
// the sweep can label every row unambiguously. The main canvas's per-axis set
// is live only while a residual rotation is being smoothed (a set parked on a
// cardinal is not live), so isAllocated() at the settled capture frame is the
// ground truth (a 'cardinal' row that still reports peraxis is the failure
// mode). Reads live ECS the harness cannot; emits one greppable line the
// sweep scorer joins by index.
void logRampPose(int shotIndex) {
    bool perAxisActive = false;
    const IREntity::EntityId mainCanvas = IRRender::getCanvas("main");
    if (mainCanvas != IREntity::kNullEntity) {
        auto perAxis =
            IREntity::getComponentOptional<IRComponents::C_PerAxisTrixelCanvases>(mainCanvas);
        if (perAxis.has_value()) {
            perAxisActive = perAxis.value()->isAllocated();
        }
    }
    const float residualDeg = IRPrefab::Camera::getResidualYaw() * 180.0f / IRMath::kPi;
    const float nominalDeg =
        (shotIndex >= 0 && shotIndex < static_cast<int>(g_state.yawRamp_.shots_.size()))
            ? g_state.yawRamp_.shots_[shotIndex].yawRadians_ * 180.0f / IRMath::kPi
            : 0.0f;
    const char *label =
        (shotIndex >= 0 && shotIndex < static_cast<int>(g_state.yawRamp_.labels_.size()))
            ? g_state.yawRamp_.labels_[shotIndex].c_str()
            : "?";
    IR_LOG_INFO(
        "RAMP-POSE idx={} label={} yaw_deg={:.3f} path={} residual_deg={:.4f}",
        shotIndex,
        label,
        nominalDeg,
        perAxisActive ? "peraxis" : "single",
        residualDeg
    );
}

// onCaptureFrame_ hook (sibling of logRampPose), installed only when
// --feeder-classify-pad is provided. Emits one greppable line per captured shot
// carrying the arm's pad and the engine's own non-vacuity witness for that
// frame. `ring_non_empty=0` on the pad-0 arm means there were no off-screen
// shadow-feeder survivors for a widened pad to promote, which makes a
// "0 changed pixels" adequacy result tautological rather than evidence —
// feeder-margin-verify.py fails that as its own verdict. Logging only; no pixel
// effect on any arm.
void logFeederClassify(int shotIndex) {
    const char *label =
        (shotIndex >= 0 && shotIndex < static_cast<int>(sizeof(kShots) / sizeof(kShots[0])))
            ? kShots[shotIndex].label_
            : "?";
    IR_LOG_INFO(
        "FEEDER-CLASSIFY idx={} label={} pad={} ring_non_empty={}",
        shotIndex,
        label,
        IRPrefab::SunShadow::feederClassifyPadIso(),
        IRPrefab::SunShadow::feederClassifyRingNonEmpty() ? 1 : 0
    );
}

void logSunBakeFootprint(int shotIndex) {
    const std::string path = "sun-footprint-" + std::to_string(shotIndex) + ".csv";
    const bool written = IRPrefab::SunShadow::writeSunBakeFootprintProbe(path);
    IR_LOG_INFO("sun-bake-footprint-probe: shot={} path={} written={}", shotIndex, path, written);
}

// Default-shot capture hook: each diagnostic reports only for a run that asked
// for it, so a flagless run keeps the empty hook it has always had.
void logDefaultShotDiagnostics(int shotIndex) {
    if (g_state.render_.feederClassifyPadSet_) {
        logFeederClassify(shotIndex);
    }
    if (IREngine::args().getFlag("--sun-bake-footprint-probe")) {
        logSunBakeFootprint(shotIndex);
    }
}

constexpr int kStaticCycleStride = 100;
constexpr int kStaticCycleThawUpdate = 4;
constexpr int kStaticCycleMoveUpdate = 6;
// A fixture that has not settled this many frames in has a script or a hold
// that never finishes.
constexpr int kStaticFixtureMaxWarmupFrames = 4000;

// --fog-los / --fog-los-disabled: the line-of-sight perf fixture. Both move the
// eight --fog-reveal circles onto a ring of radius kFogLosRingRadius inside the
// fog footprint (radius 32, observers standing on a FIELD SDF terrain slab
// under the BODY grid) and add a FIELD SDF wall along x = 0, so every source has
// both visible and occluded ground. --fog-los gates every source at eye height
// kFogLosEyeHeight; --fog-los-disabled is the identical scene with LOS off —
// the A/B control. Both imply --fog-reveal; bare --fog-reveal keeps its
// outside-the-field circles. The scene's grid pre-reveal (gridRevealRadius, at
// least 128) covers every disc, so every gated pixel is already fully revealed and the
// fog pass's gate is output-invariant there: it measures the pass's skip, not
// the march. --fog-los-unexplored drops that pre-reveal, leaving every in-disc
// march live — the arm that measures the march itself.
constexpr float kFogLosRingRadius = 24.0f;
constexpr float kFogLosRadius = 32.0f;
constexpr float kFogLosEyeHeight = 1.5f;
// Terrain slab: top interior voxel centre z 33 under the grid's z <= 31.5.
constexpr vec3 kFogLosTerrainCenter{0.0f, 0.0f, 34.5f};
constexpr vec4 kFogLosTerrainSize{128.0f, 128.0f, 2.0f, 0.0f};
constexpr float kFogLosObserverZ = 33.5f;
constexpr vec3 kFogLosWallCenter{0.5f, 0.5f, 27.5f};
constexpr vec4 kFogLosWallSize{2.0f, 120.0f, 12.0f, 0.0f};
// --fog-world-pan: the camera pans +X at kFogWorldPanCellsPerFrame cells per
// rendered frame, one field-chunk crossing every 8 frames and one region
// column entry every 128, so the window gather's strip path is measured.
// --fog-world-pan-persist adds a persistence root populated before
// measurement: a band of radius-24 discs every 64 cells along the pan path,
// flushed to disk and then evicted, so every region column entered loads from
// disk. --fog-teleport (with the persist root, in place of the pan) reveals a
// radius-1024 disc at two poses 8192 cells apart, flushes and evicts them, and
// jumps between the poses every kFogTeleportPeriodFrames frames: each jump is
// a whole-window re-expansion over a dense save. The gather's cost lands in
// the `fogWindowGather` CPU phase row.
constexpr int kFogWorldPanCellsPerFrame = 4;
constexpr int kFogWorldPanBandStep = 64;
constexpr int kFogWorldPanBandRadius = 24;
constexpr int kFogWorldPanBandLength = 2048;
constexpr int kFogTeleportPeriodFrames = 30;
constexpr int kFogTeleportRadius = IRPrefab::Fog::kFogRevealRadiusMax;
constexpr ivec2 kFogTeleportPoseB{8192, 0};
constexpr const char *kFogWorldPanSaveRoot = "save_files/fog_world_pan_perf";

// --fog-tier: the vision-source tier's budget fixture. Every frame clears the
// vision set, re-adds the eight --fog-reveal analytic circles to fill the cap,
// then adds kFogTierSources field-tier sources of radius kFogTierRadius on
// concentric rings inside the revealed grid, each advancing
// kFogTierCellsPerFrame cells along its ring, so every frame re-stamps the
// transient layer and the gather re-expands the chunks the discs left and
// entered (the `fogWindowGather` phase row).
constexpr int kFogTierSources = 64;
constexpr float kFogTierRadius = 16.0f;
constexpr int kFogTierRings = 8;
constexpr float kFogTierInnerRing = 24.0f;
constexpr float kFogTierRingStep = 12.0f;
constexpr float kFogTierCellsPerFrame = 1.5f;

void accumulateFogStats(
    IRPrefab::Fog::WorldFieldStats &into, const IRPrefab::Fog::WorldFieldStats &stats
) {
    into.probes_ += stats.probes_;
    into.loads_ += stats.loads_;
    into.saves_ += stats.saves_;
    into.evictions_ += stats.evictions_;
}

// --fog-reveal-sweep: eight vision circles inside the grid, orbiting one cell
// of arc per frame, so cells cross a rim every frame and the BODY carrier
// re-stamp path runs at its worst; the grid stays unexplored so only the
// circles reveal. FOG-RESTAMP reports the per-frame re-stamped voxel count.
constexpr float kFogSweepRingRadius = 20.0f;
constexpr float kFogSweepCircleRadius = 8.0f;
constexpr float kFogSweepCircleEdge = 1.0f;
// --fog-reveal-surface: every analytic source of the fixture gets a soft
// ceiling and the canvas treatment is on, so the fog pass runs its treated
// paint path; applied after each fixture authors its sources.
constexpr float kFogRevealSurfaceCeiling = 4.0f;
constexpr float kFogRevealSurfaceFade = 4.0f;
constexpr float kFogRevealSurfaceDensity = 0.5f;

void applyFogRevealSurface() {
    if (!g_state.fog_.fogRevealSurface_) {
        return;
    }
    const auto &fog =
        IREntity::getComponent<IRComponents::C_CanvasFogOfWar>(IRRender::getActiveCanvasEntity());
    for (int slot = 0; slot < fog.observers_.visionCircleCount_; ++slot) {
        IRPrefab::Fog::setVisionCircleCeiling(
            slot,
            kFogRevealSurfaceCeiling,
            kFogRevealSurfaceFade
        );
    }
    IRPrefab::Fog::setRevealSurfaceTreatment(kFogRevealSurfaceDensity);
}

void driveFogRevealSweep() {
    const float turn = static_cast<float>(g_state.fog_.fogSweepFrame_++) / kFogSweepRingRadius;
    IRPrefab::Fog::clearVisionCircles();
    for (int i = 0; i < IRComponents::kMaxFogVisionCircles; ++i) {
        const float angle = turn + IRMath::kTwoPi * static_cast<float>(i) /
                                       static_cast<float>(IRComponents::kMaxFogVisionCircles);
        IRPrefab::Fog::addVisionCircle(
            kFogSweepRingRadius * IRMath::cos(angle),
            kFogSweepRingRadius * IRMath::sin(angle),
            kFogSweepCircleRadius,
            kFogSweepCircleEdge
        );
    }
}

PerfGridMode parseMode(const std::string &value) {
    if (value == "voxel_set" || value == "voxel") {
        return PerfGridMode::VoxelSet;
    }
    if (value == "sdf" || value == "shape") {
        return PerfGridMode::Sdf;
    }
    if (value == "dense_set" || value == "dense") {
        return PerfGridMode::DenseSet;
    }
    if (value == "hollow_set" || value == "hollow") {
        return PerfGridMode::HollowSet;
    }
    if (value == "gallery") {
        return PerfGridMode::Gallery;
    }
    IR_LOG_WARN("Unknown perf_grid mode '{}'; using voxel_set", value);
    return PerfGridMode::VoxelSet;
}

const char *modeName(PerfGridMode mode) {
    switch (mode) {
    case PerfGridMode::VoxelSet:
        return "voxel_set";
    case PerfGridMode::Sdf:
        return "sdf";
    case PerfGridMode::DenseSet:
        return "dense_set";
    case PerfGridMode::HollowSet:
        return "hollow_set";
    case PerfGridMode::Gallery:
        return "gallery";
    }
    return "voxel_set";
}

WaveMode parseWaveMode(const std::string &value) {
    if (value == "rigid") {
        return WaveMode::Rigid;
    }
    if (value == "per_cell") {
        return WaveMode::PerCell;
    }
    IR_LOG_WARN("Unknown perf_grid wave_mode '{}'; using per_cell", value);
    return WaveMode::PerCell;
}

const char *waveModeName(WaveMode mode) {
    switch (mode) {
    case WaveMode::Rigid:
        return "rigid";
    case WaveMode::PerCell:
        return "per_cell";
    }
    return "rigid";
}

template <typename T> void readLuaValue(sol::table table, const char *key, T &out) {
    sol::object value = table[key];
    if (value.valid() && value.is<T>()) {
        out = value.as<T>();
    }
}

void applyPerfGridTable(sol::table perfGrid) {
    std::string mode = modeName(g_state.settings_.mode_);
    readLuaValue(perfGrid, "mode", mode);
    g_state.settings_.mode_ = parseMode(mode);
    readLuaValue(perfGrid, "grid_size", g_state.settings_.gridSize_);
    readLuaValue(perfGrid, "spacing", g_state.settings_.spacing_);
    std::string waveMode = waveModeName(g_state.settings_.waveMode_);
    readLuaValue(perfGrid, "wave_mode", waveMode);
    g_state.settings_.waveMode_ = parseWaveMode(waveMode);
    readLuaValue(perfGrid, "wave_amplitude", g_state.settings_.waveAmplitude_);
    readLuaValue(perfGrid, "wave_period_seconds", g_state.settings_.wavePeriodSeconds_);
    readLuaValue(perfGrid, "wave_offscreen", g_state.settings_.waveOffscreen_);
    readLuaValue(perfGrid, "fog_stagger_period", g_state.settings_.fogStaggerPeriod_);
    readLuaValue(perfGrid, "fog_window_period", g_state.settings_.fogWindowPeriod_);
    readLuaValue(perfGrid, "zoom", g_state.settings_.initialZoom_);
}

void applyConfigTable() {
    IRScript::LuaScript configScript{IREngine::resolveScriptPath("config.lua").c_str()};
    sol::table perfGrid = configScript.getTable("perf_grid");
    if (!perfGrid.valid()) {
        return;
    }
    applyPerfGridTable(perfGrid);
}

void applyConfigPreset(const std::string &presetPath) {
    if (presetPath.empty()) {
        return;
    }
    IRScript::LuaScript presetScript{presetPath.c_str()};
    sol::table perfGrid = presetScript.getTable("perf_grid");
    if (!perfGrid.valid()) {
        IR_LOG_WARN("--config-preset '{}': no perf_grid table found, skipping", presetPath);
        return;
    }
    IR_LOG_INFO("Applying config preset: {}", presetPath);
    applyPerfGridTable(perfGrid);
}

void applyCliOverrides() {
    if (g_state.cliOverrides_.modeSet_) {
        g_state.settings_.mode_ = g_state.cliOverrides_.mode_;
    }
    if (g_state.cliOverrides_.gridSizeSet_) {
        g_state.settings_.gridSize_ = g_state.cliOverrides_.gridSize_;
    }
    if (g_state.cliOverrides_.zoomSet_) {
        g_state.settings_.initialZoom_ = g_state.cliOverrides_.zoom_;
    }
    if (g_state.cliOverrides_.yawSet_) {
        g_state.settings_.initialYaw_ = g_state.cliOverrides_.yaw_;
    }
    if (g_state.cliOverrides_.waveAmplitudeSet_) {
        g_state.settings_.waveAmplitude_ = g_state.cliOverrides_.waveAmplitude_;
    }
    if (g_state.cliOverrides_.waveModeSet_) {
        g_state.settings_.waveMode_ = g_state.cliOverrides_.waveMode_;
    }
    if (g_state.cliOverrides_.fogStaggerPeriodSet_) {
        g_state.settings_.fogStaggerPeriod_ = g_state.cliOverrides_.fogStaggerPeriod_;
    }
    if (g_state.cliOverrides_.fogWindowPeriodSet_) {
        g_state.settings_.fogWindowPeriod_ = g_state.cliOverrides_.fogWindowPeriod_;
    }
}

// Register perf_grid's custom flags on the engine-owned parser. --help /
// --auto-screenshot / --config-preset are pre-registered by the Parser ctor;
// IREngine::init(argc, argv) parses common + these in one pass, so --help lists
// every flag and exits before any window/GL/Metal init.
void registerCliArgs() {
    IRArgs::Parser &args = IREngine::args();
    args.optionalInt(
        "--auto-profile",
        "Run N frames (default 300) collecting CPU+GPU per-stage timing, then exit",
        300
    );
    args.flag("--occlusion-cull", "Enable exact current-frame cardinal voxel occlusion culling");
    args.flag("--no-occlusion-cull", "Disable cardinal voxel occlusion culling");
    args.flag("--legacy-depth-shadows", "Benchmark the legacy point-depth shadow caster");
    args.flag(
        "--count-voxel-winners",
        "Count distinct cardinal texel winners in the profile report (a counted run "
        "takes the cardinal-election program)"
    );
    args.flag(
        "--sun-bake-footprint-probe",
        "On capture frames, write the sun bake's per-workgroup texel footprint census to "
        "sun-footprint-<shot>.csv (stalls GPU)"
    );
    args.flag("--no-overlay", "Drop PERF_STATS_OVERLAY so a captured frame is deterministic");
    args.flag(
        "--no-sun-shadows",
        "Disable sun shadows so the cull collapses to the visible viewport (occlusion-cull "
        "measurement baseline)"
    );
    args.flag(
        "--no-per-voxel-occlusion",
        "Disable per-voxel Hi-Z refinement, retaining the cardinal NONE chunk cull"
    );
    args.integer(
        "--feeder-classify-pad",
        "Diagnostic iso-texel pad on the shadow-feeder classify box only (#3010). "
        "Positive promotes off-screen feeders to visibles, negative demotes "
        "on-screen winners to feeders; 0 (default) is byte-identical to master. "
        "Drives scripts/feeder-margin-verify.py",
        0
    );
    args.flag(
        "--wave-freeze",
        "Bake each cell's wave phase-0 offset into its spawn position instead of "
        "attaching C_PeriodicIdle; makes voxel_set/sdf wave content static and "
        "deterministic (#2332)"
    );
    args.flag(
        "--no-static",
        "Create the --wave-freeze cells dynamic instead of static: the all-dynamic "
        "twin of every static-resident fixture"
    );
    args.number(
        "--moving-fraction",
        "With --wave-freeze, the fraction of cells (every round(1/F)-th by index) "
        "that stays dynamic and carries the per-cell wave",
        0.0f
    );
    args.flag(
        "--static-cycle",
        "With --wave-freeze, thaw every hundredth cell, raise it two cells and "
        "freeze it again, keyed on the fixed-update count"
    );
    args.flag(
        "--recolor-every-update",
        "Recolor every voxel set to its own color on every fixed update"
    );
    args.flag(
        "--fog-reveal",
        "Tag every voxel-set entity for entity-anchor fog evaluation against 8 outside circles"
    );
    args.flag(
        "--fog-ghost-heavy",
        "Hold every voxel BODY at its spawn pose while its live pose is far outside the view"
    );
    args.flag(
        "--fog-ghost-sighting",
        "The --fog-ghost-heavy arm with its remembered footprint inside a vision circle"
    );
    args.flag("--fog-ghost-heavy-hide", "Matched HIDE control for --fog-ghost-heavy");
    args.flag(
        "--fog-los",
        "Line-of-sight perf fixture: the 8 --fog-reveal circles move into the fog footprint "
        "(radius 32) over a flagged terrain slab and wall, each gated at eye height 1.5; "
        "implies --fog-reveal"
    );
    args.flag(
        "--fog-los-disabled",
        "The --fog-los scene with line of sight off (the A/B control); implies --fog-reveal"
    );
    args.flag(
        "--fog-los-unexplored",
        "With --fog-los or --fog-los-disabled: skip the grid pre-reveal so every in-disc "
        "line-of-sight march is live; ignored without either"
    );
    args.flag(
        "--fog-world-pan",
        "Pan the camera +X at 4 cells per frame so the fog window gather crosses a field "
        "chunk every 8 frames (the `fogWindowGather` phase row)"
    );
    args.flag(
        "--fog-world-pan-persist",
        "Give the fog field a persistence root populated with a band of revealed discs "
        "along the pan path, flushed and evicted before measurement, so every region "
        "column the window enters loads from disk"
    );
    args.flag(
        "--fog-teleport",
        "With --fog-world-pan-persist: reveal a radius-1024 disc at two poses 8192 cells "
        "apart, flush and evict them, then jump the camera between the poses every 30 "
        "frames (whole-window re-expansions over a dense save); replaces the pan"
    );
    args.flag(
        "--fog-tier",
        "Vision-source tier budget: every frame, eight analytic circles fill the cap and 64 "
        "field-tier sources of radius 16 move along rings inside the grid (the "
        "`fogWindowGather` phase row)"
    );
    args.flag(
        "--fog-reveal-sweep",
        "Orbit 8 vision circles inside the grid one cell per frame on an unexplored grid, so "
        "adopted cells cross a rim every frame; logs FOG-RESTAMP"
    );
    args.flag(
        "--fog-reveal-surface",
        "With a fog fixture: cap every analytic source with a soft ceiling (4 above its "
        "observer, fading over 4) and enable the canvas reveal-surface treatment (dissolve "
        "density 0.5), the treatment-enabled perf fixture"
    );
    args.string(
        "--mode",
        "Scene mode: voxel_set | sdf | dense_set | hollow_set | gallery",
        "voxel_set"
    );
    args.integer("--grid-size", "Grid edge in cells", 64);
    args.number("--zoom", "Initial camera zoom", 0.5f);
    args.number("--yaw", "Initial camera Z-yaw in radians", 0.0f);
    args.number(
        "--yaw-step",
        "Camera Z-yaw advance per rendered frame in radians; frame N renders at "
        "--yaw + (N - 1) * step",
        0.0f
    );
    args.flag(
        "--pivot-origin",
        "Pin the camera yaw pivot at the grid centre so the view depends on the yaw alone "
        "(implied by --yaw-step and --yaw-first-frame)"
    );
    args.flag(
        "--default-pivot",
        "Keep the engine's default yaw pivot under a driven yaw: the control that shows the "
        "view then depends on how the run began"
    );
    args.number(
        "--yaw-first-frame",
        "Render frame 1 at this Z-yaw in radians, then follow --yaw and --yaw-step: one pose "
        "reached from a different first frame",
        0.0f
    );
    args.integer(
        "--capture-frame",
        "Request one screenshot after this rendered frame; its readback lands in that frame's time",
        0
    );
    args.flag("--occlusion-motion", "Capture the first rendered frame after each camera change");
    args.flag("--yaw-ramp", "Rotated-solidity validation sweep (#1882/#1883)");
    args.flag(
        "--yaw-ramp-crops",
        "Attach a center ROI crop to each near-cardinal residual --yaw-ramp pose"
    );
    args.flag(
        "--yaw-ramp-wave",
        "Use the wider-angle wave-freeze coset-collision pose table instead of the "
        "near-cardinal residual table (#2332)"
    );
    args.number("--wave-amplitude", "Per-frame idle wave amplitude (0 = static scene)", 0.0f);
    args.string(
        "--wave-mode",
        "Wave motion: per_cell (traveling wave) | rigid (block glides right)",
        "per_cell"
    );
    args.integer("--fog-stagger-period", "Fog BODY strided evaluation period", 1);
    args.integer("--fog-window-period", "Fog BODY contiguous-block window period", 1);
    args.string("--depth-probe", "Per-frame composite-depth readback at framebuffer pixel X,Y", "");
    args.flag(
        "--sun-face-index-probe",
        "Dump sun face tile counters and record demand on the final auto-profile frame (stalls GPU)"
    );
    args.integer(
        "--sun-record-capacity",
        "Initial sun face record pool capacity, a power of two (0 keeps the engine default)",
        0
    );
    args.integer(
        "--sun-record-ceiling",
        "Largest sun face record pool growth may reach; equal to the capacity freezes it (0 "
        "default)",
        0
    );
    args.enumValue(
        "--debug-overlay",
        "Lighting/composite debug overlay",
        {"none",
         "ao",
         "light_level",
         "shadow",
         "peraxis_id",
         "peraxis_origin",
         "unlit",
         "peraxis_margin"},
        "none"
    );
}

// Read the parsed values back into the settings/override structs. Runs AFTER
// IREngine::init(argc, argv) has parsed. The CLI-override precedence (defaults <
// config.lua < preset < CLI) is unchanged: a flag only sets its `*Set_` gate
// when actually provided, so config/preset values stand otherwise.
void readCliArgs() {
    const IRArgs::Parser &args = IREngine::args();

    // Engine-common args now own these.
    g_state.autoProfile_.warmupFrames_ = args.autoScreenshotWarmupFrames();
    g_state.cliOverrides_.configPreset_ = args.configPreset();

    // --auto-profile: 0 when absent, else the frame count (300 if bare).
    if (args.wasProvided("--auto-profile")) {
        g_state.autoProfile_.frames_ = args.getInt("--auto-profile");
    }
    g_state.render_.occlusionCull_ = args.getFlag("--occlusion-cull");
    g_state.render_.noOverlay_ = args.getFlag("--no-overlay");
    g_state.render_.noSunShadows_ = args.getFlag("--no-sun-shadows");
    g_state.render_.debugOverlay_ =
        IRRender::debugOverlayModeFromString(args.getEnum("--debug-overlay").c_str());
    g_state.render_.noPerVoxelOcclusion_ = args.getFlag("--no-per-voxel-occlusion");
    g_state.staticFixture_.waveFreeze_ = args.getFlag("--wave-freeze");
    g_state.staticFixture_.noStatic_ = args.getFlag("--no-static");
    g_state.staticFixture_.staticCycle_ = args.getFlag("--static-cycle");
    g_state.staticFixture_.recolorEveryUpdate_ = args.getFlag("--recolor-every-update");
    const float movingFraction = args.getFloat("--moving-fraction");
    g_state.staticFixture_.movingStride_ =
        movingFraction > 0.0f ? IRMath::max(1, IRMath::roundHalfUp(1.0f / movingFraction)) : 0;
    g_state.fog_.fogReveal_ = args.getFlag("--fog-reveal");
    g_state.fog_.fogGhostSighting_ = args.getFlag("--fog-ghost-sighting");
    g_state.fog_.fogGhostHeavy_ =
        args.getFlag("--fog-ghost-heavy") || g_state.fog_.fogGhostSighting_;
    g_state.fog_.fogGhostHeavyHide_ = args.getFlag("--fog-ghost-heavy-hide");
    g_state.fog_.fogReveal_ =
        g_state.fog_.fogReveal_ || g_state.fog_.fogGhostHeavy_ || g_state.fog_.fogGhostHeavyHide_;
    if (args.getFlag("--fog-los")) {
        g_state.fog_.fogLos_ = FogLosFixture::ENABLED;
    } else if (args.getFlag("--fog-los-disabled")) {
        g_state.fog_.fogLos_ = FogLosFixture::DISABLED;
    }
    if (g_state.fog_.fogLos_ != FogLosFixture::NONE) {
        g_state.fog_.fogReveal_ = true;
        g_state.fog_.fogLosUnexplored_ = args.getFlag("--fog-los-unexplored");
    }
    g_state.fog_.fogWorldPanPersist_ = args.getFlag("--fog-world-pan-persist");
    g_state.fog_.fogTeleport_ = args.getFlag("--fog-teleport") && g_state.fog_.fogWorldPanPersist_;
    g_state.fog_.fogWorldPan_ = args.getFlag("--fog-world-pan") && !g_state.fog_.fogTeleport_;
    if (args.getFlag("--fog-teleport") && !g_state.fog_.fogWorldPanPersist_) {
        IR_LOG_WARN("--fog-teleport needs --fog-world-pan-persist; ignoring");
    }
    g_state.fog_.fogTier_ = args.getFlag("--fog-tier");
    g_state.fog_.fogRevealSweep_ = args.getFlag("--fog-reveal-sweep");
    g_state.fog_.fogRevealSurface_ = args.getFlag("--fog-reveal-surface");
    g_state.render_.feederClassifyPadSet_ = args.wasProvided("--feeder-classify-pad");
    g_state.render_.feederClassifyPad_ = args.getInt("--feeder-classify-pad");

    if (args.wasProvided("--mode")) {
        g_state.cliOverrides_.mode_ = parseMode(args.getString("--mode"));
        g_state.cliOverrides_.modeSet_ = true;
    }
    if (args.wasProvided("--grid-size")) {
        const int gridSize = args.getInt("--grid-size");
        if (gridSize > 0) {
            g_state.cliOverrides_.gridSize_ = gridSize;
            g_state.cliOverrides_.gridSizeSet_ = true;
        }
    }
    if (args.wasProvided("--zoom")) {
        const float zoom = args.getFloat("--zoom");
        if (zoom > 0.0f) {
            g_state.cliOverrides_.zoom_ = zoom;
            g_state.cliOverrides_.zoomSet_ = true;
        }
    }
    if (args.wasProvided("--yaw")) {
        g_state.cliOverrides_.yaw_ = args.getFloat("--yaw");
        g_state.cliOverrides_.yawSet_ = true;
    }
    if (args.wasProvided("--yaw-step")) {
        g_state.cliOverrides_.yawStep_ = args.getFloat("--yaw-step");
    }
    g_state.cliOverrides_.pivotOrigin_ = args.getFlag("--pivot-origin");
    g_state.cliOverrides_.defaultPivot_ = args.getFlag("--default-pivot");
    if (args.wasProvided("--yaw-first-frame")) {
        g_state.cliOverrides_.yawFirstFrame_ = args.getFloat("--yaw-first-frame");
        g_state.cliOverrides_.yawFirstFrameSet_ = true;
    }
    if (args.wasProvided("--capture-frame")) {
        g_state.cliOverrides_.captureFrame_ = args.getInt("--capture-frame");
    }
    const bool drivenYaw =
        g_state.cliOverrides_.yawStep_ != 0.0f || g_state.cliOverrides_.yawFirstFrameSet_;
    // An auto-screenshot shot table sets the camera yaw of every shot, so with a
    // driven yaw two writers would fight over it each frame; and the two pivot
    // flags name opposite pivots, one of which is only the default's control.
    const char *conflict = nullptr;
    if ((g_state.staticFixture_.movingStride_ > 0 || g_state.staticFixture_.staticCycle_) &&
        !g_state.staticFixture_.waveFreeze_) {
        conflict = "--moving-fraction and --static-cycle need --wave-freeze";
    } else if (drivenYaw && args.autoScreenshotWarmupFrames() > 0) {
        conflict = "--yaw-step and --yaw-first-frame cannot be combined with --auto-screenshot";
    } else if (g_state.cliOverrides_.pivotOrigin_ && g_state.cliOverrides_.defaultPivot_) {
        conflict = "--pivot-origin and --default-pivot name opposite pivots";
    } else if (g_state.cliOverrides_.defaultPivot_ && !drivenYaw) {
        conflict = "--default-pivot only applies to a driven yaw (--yaw-step, --yaw-first-frame)";
    }
    if (conflict != nullptr) {
        std::fprintf(stderr, "IRPerfGrid: %s\n", conflict);
        std::exit(2);
    }
    g_state.cliOverrides_.yawRamp_ = args.getFlag("--yaw-ramp");
    g_state.cliOverrides_.yawRampCrops_ = args.getFlag("--yaw-ramp-crops");
    g_state.cliOverrides_.yawRampWave_ = args.getFlag("--yaw-ramp-wave");
    if (args.wasProvided("--wave-amplitude")) {
        // 0.0 = static scene (no per-frame voxel motion). Useful for isolating
        // per-frame upload cost in profiler runs.
        g_state.cliOverrides_.waveAmplitude_ = args.getFloat("--wave-amplitude");
        g_state.cliOverrides_.waveAmplitudeSet_ = true;
    }
    if (args.wasProvided("--wave-mode")) {
        g_state.cliOverrides_.waveMode_ = parseWaveMode(args.getString("--wave-mode"));
        g_state.cliOverrides_.waveModeSet_ = true;
    }
    if (args.wasProvided("--fog-stagger-period")) {
        const int period = args.getInt("--fog-stagger-period");
        if (period > 0) {
            g_state.cliOverrides_.fogStaggerPeriod_ = period;
            g_state.cliOverrides_.fogStaggerPeriodSet_ = true;
        }
    }
    if (args.wasProvided("--fog-window-period")) {
        const int period = args.getInt("--fog-window-period");
        if (period > 0) {
            g_state.cliOverrides_.fogWindowPeriod_ = period;
            g_state.cliOverrides_.fogWindowPeriodSet_ = true;
        }
    }
    if (args.wasProvided("--depth-probe")) {
        // `--depth-probe X,Y`: IRArgs has no pair type, so the comma
        // split lives demo-side (shared IRPrefab::DepthProbe::parsePixelArg).
        ivec2 pixel;
        if (IRPrefab::DepthProbe::parsePixelArg(
                args.getString("--depth-probe"),
                pixel,
                "--depth-probe"
            )) {
            g_state.cliOverrides_.depthProbeSet_ = true;
            g_state.cliOverrides_.depthProbePixel_ = pixel;
        }
    }
}

void validateSettings() {
    g_state.settings_.gridSize_ = IRMath::max(1, g_state.settings_.gridSize_);
    g_state.settings_.spacing_ = IRMath::max(0.25f, g_state.settings_.spacing_);
    g_state.settings_.wavePeriodSeconds_ = IRMath::max(0.1f, g_state.settings_.wavePeriodSeconds_);
    g_state.settings_.fogStaggerPeriod_ = IRMath::max(1, g_state.settings_.fogStaggerPeriod_);
    g_state.settings_.fogWindowPeriod_ = IRMath::max(1, g_state.settings_.fogWindowPeriod_);

    const int poolEdge = IRRender::VoxelPoolConfig::getEdge();
    if (g_state.settings_.mode_ == PerfGridMode::VoxelSet &&
        g_state.settings_.gridSize_ > poolEdge) {
        IR_LOG_WARN(
            "voxel_set mode requested grid_size={}, but the global voxel pool holds only {}^3 "
            "single-voxel entities. Clamping grid_size to {}.",
            g_state.settings_.gridSize_,
            poolEdge,
            poolEdge
        );
        g_state.settings_.gridSize_ = poolEdge;
    }

    const int entityCount =
        g_state.settings_.gridSize_ * g_state.settings_.gridSize_ * g_state.settings_.gridSize_;
    if (g_state.settings_.mode_ == PerfGridMode::VoxelSet &&
        entityCount == IRRender::VoxelPoolConfig::getTotalSize()) {
        IR_LOG_WARN(
            "perf_grid voxel_set mode will allocate all {} voxels in the global pool; "
            "do not add particle or other voxel-pool consumers to this scene.",
            IRRender::VoxelPoolConfig::getTotalSize()
        );
    }
}

Color colorForCell(int x, int y, int z, int gridSize) {
    const float denom = static_cast<float>(IRMath::max(gridSize - 1, 1));
    return Color{
        static_cast<std::uint8_t>(80 + 120.0f * (static_cast<float>(x) / denom)),
        static_cast<std::uint8_t>(120 + 100.0f * (static_cast<float>(y) / denom)),
        static_cast<std::uint8_t>(160 + 80.0f * (static_cast<float>(z) / denom)),
        255
    };
}

C_PeriodicIdle makeWaveIdle(int x, int y, int z) {
    const float amplitude = g_state.settings_.waveOffscreen_
                                ? g_state.settings_.waveAmplitude_ * 6.0f
                                : g_state.settings_.waveAmplitude_;

    // Rigid: whole block glides along the screen-right iso axis, every
    // cell in phase. World (1,-1,0) -> iso.x=-2, iso.y=0 (screen-Y flat
    // at cardinal yaw); pos3DtoPos2DScreen negates iso.x via its
    // vec2(-1, screenY) factor, so iso.x=-2 lands at +screen-x -- right,
    // not left. PerCell: the default; a per-cell phase gradient makes a
    // z-axis wave travel through the volume.
    vec3 amplitudeVec;
    float phase = 0.0f;
    if (g_state.settings_.waveMode_ == WaveMode::Rigid) {
        amplitudeVec = IRMath::normalize(vec3(1.0f, -1.0f, 0.0f)) * amplitude;
    } else {
        const float wavelength =
            IRMath::max(8.0f, static_cast<float>(g_state.settings_.gridSize_) * 0.5f);
        phase = IRMath::kTwoPi * static_cast<float>(x + y + z) / wavelength;
        amplitudeVec = vec3(0.0f, 0.0f, amplitude);
    }

    C_PeriodicIdle idle{amplitudeVec, g_state.settings_.wavePeriodSeconds_, phase};
    idle.addStageDurationSeconds(
        0.0f,
        g_state.settings_.wavePeriodSeconds_ * 0.5f,
        -1.0f,
        1.0f,
        IREasingFunctions::kSineEaseInOut
    );
    idle.addStageDurationSeconds(
        g_state.settings_.wavePeriodSeconds_ * 0.5f,
        g_state.settings_.wavePeriodSeconds_ * 0.5f,
        1.0f,
        -1.0f,
        IREasingFunctions::kSineEaseInOut
    );
    return idle;
}

// --wave-freeze: what makeWaveIdle's traveling wave would read at
// phase 0 (t=0), i.e. before PERIODIC_IDLE's first tick(). Delegates to
// C_PeriodicIdle::valueAtAngle so the wrap + stage-search + easing lives in
// one place next to tick(), rather than re-deriving the sine-ease math here.
vec3 waveFreezeOffset(int x, int y, int z) {
    C_PeriodicIdle idle = makeWaveIdle(x, y, z);
    return idle.valueAtAngle(idle.angle_);
}

vec3 positionForCell(int x, int y, int z) {
    const float center = (static_cast<float>(g_state.settings_.gridSize_) - 1.0f) * 0.5f;
    return (vec3(x, y, z) - vec3(center)) * g_state.settings_.spacing_;
}

C_ShapeDescriptor makeFogGovernedBox(Color color) {
    // The SDF grid belongs to the fog canvas for its whole lifetime. Declare
    // governance in the creation bundle so profiling starts on final archetypes.
    C_ShapeDescriptor shape{
        IRRender::ShapeType::BOX,
        vec4(1.0f, 1.0f, 1.0f, 0.0f),
        color,
    };
    shape.flags_ |= IRRender::SHAPE_FLAG_FOG_BODY | IRRender::SHAPE_FLAG_FOG_HIDDEN;
    return shape;
}

// Gallery mode (reduction harness). Static, no wave, no idle. Every
// entity is far enough from its neighbors that silhouettes never overlap on
// screen at the gallery shot zooms, so a broken cube is readable in isolation.
void createGalleryEntities() {
    struct GalleryShape {
        const char *label_;
        ivec3 size_;
        bool carveL_; // deactivate the (+x,+y) quadrant → L cross-section
    };
    constexpr GalleryShape kShapes[] = {
        {"cube1", ivec3(1, 1, 1), false},
        {"cube2", ivec3(2, 2, 2), false},
        {"cube3", ivec3(3, 3, 3), false},
        {"cube4", ivec3(4, 4, 4), false},
        {"slab", ivec3(6, 3, 2), false},
        {"tower", ivec3(1, 1, 5), false},
        {"plate", ivec3(5, 5, 1), false},
        {"lshape", ivec3(4, 4, 4), true},
    };
    constexpr Color kPalette[] = {
        Color{235, 120, 100, 255},
        Color{90, 200, 190, 255},
        Color{235, 200, 90, 255},
        Color{170, 120, 235, 255},
        Color{120, 220, 120, 255},
        Color{110, 150, 240, 255},
        Color{240, 150, 190, 255},
        Color{150, 230, 200, 255},
    };
    constexpr int kShapeCount = static_cast<int>(sizeof(kShapes) / sizeof(kShapes[0]));
    constexpr int kStride = 9; // ≥ max shape edge (6) + clear air

    auto spawnShape = [&](const GalleryShape &shape, vec3 pos, Color color) {
        EntityId entity = IREntity::createEntity(
            C_LocalTransform{pos},
            C_VoxelSetNew{shape.size_, color, false},
            C_Modifiers{}
        );
        if (shape.carveL_) {
            auto setOpt = IREntity::getComponentOptional<C_VoxelSetNew>(entity);
            if (setOpt.has_value()) {
                setOpt.value()->carve([](vec3 localPos) {
                    return localPos.x >= 2.0f && localPos.y >= 2.0f;
                });
            }
        }
        return entity;
    };

    // Row A — isolated shapes at INTEGER world positions, spread along the
    // screen-right iso axis (world (1,-1,0)).
    // Row B — the same shapes at FRACTIONAL offsets (the mid-wave regime a
    // gliding entity passes through), isolated the same way.
    for (int i = 0; i < kShapeCount; ++i) {
        // Integer spread: row A must sit at EXACT integer world positions so
        // the two rows isolate the position-fraction variable cleanly.
        const float d = static_cast<float>((i - kShapeCount / 2) * kStride);
        const Color color = kPalette[i];
        spawnShape(kShapes[i], vec3(d - 9.0f, -d - 9.0f, 0.0f), color);
        spawnShape(kShapes[i], vec3(d + 9.0f + 0.37f, -d + 9.0f + 0.13f, 0.5f), color);
    }

    // Contact pairs at screen center — the minimal cross-entity cases the
    // rows deliberately exclude. No occupancy stamping: the shared faces
    // stay marked exposed, exactly like the moving per-cell grid.
    const Color pairColorA{230, 230, 230, 255};
    const Color pairColorB{140, 140, 220, 255};
    // Face-to-face contact along x.
    spawnShape({"pairA0", ivec3(2, 2, 2), false}, vec3(-5.0f, 0.0f, 0.0f), pairColorA);
    spawnShape({"pairA1", ivec3(2, 2, 2), false}, vec3(-3.0f, 0.0f, 0.0f), pairColorB);
    // Staircase contact: half-cell vertical offset across the shared face.
    spawnShape({"pairB0", ivec3(2, 2, 2), false}, vec3(3.0f, -3.0f, 0.0f), pairColorA);
    spawnShape({"pairB1", ivec3(2, 2, 2), false}, vec3(5.0f, -3.0f, -0.5f), pairColorB);
}

void createGridEntities() {
    if (g_state.settings_.mode_ == PerfGridMode::Gallery) {
        IR_LOG_INFO("Creating perf_grid gallery scene (rotated-solidity validation, #2411)");
        createGalleryEntities();
        return;
    }
    const int n = g_state.settings_.gridSize_;
    const int expectedEntities = n * n * n;
    IR_LOG_INFO(
        "Creating perf_grid mode={} grid_size={} entity_count={} spacing={} wave_mode={} "
        "wave_amplitude={} wave_period={}",
        modeName(g_state.settings_.mode_),
        n,
        expectedEntities,
        g_state.settings_.spacing_,
        waveModeName(g_state.settings_.waveMode_),
        g_state.settings_.waveAmplitude_,
        g_state.settings_.wavePeriodSeconds_
    );
    if (g_state.settings_.mode_ == PerfGridMode::Sdf) {
        IR_LOG_INFO(
            "perf_grid sdf: geometry is SDF-only — voxel pool stays empty, so occupancy-driven AO "
            "and light-volume LOS do not see these boxes. Visuals differ from voxel_set; see "
            "docs/perf/metal_perf_grid_baseline.md (IRPerfGrid mode parity)."
        );
    }

    if (g_state.settings_.mode_ == PerfGridMode::DenseSet ||
        g_state.settings_.mode_ == PerfGridMode::HollowSet) {
        // Single big `C_VoxelSetNew` of size n³ centered at the origin — same
        // pool occupancy as voxel_set mode, but every voxel shares the entity
        // so the only thing varying is the active-mask bit pattern. Dense
        // leaves every slot active; hollow drops the interior so the mask
        // covers only the cube's outer shell (~6n² / n³ → ≤10% for n ≥ 60),
        // exercising the compaction path on the same voxel buffer.
        const Color color = colorForCell(n / 2, n / 2, n / 2, n);
        const ivec3 size{n, n, n};
        const vec3 originOffset{-(n - 1) * 0.5f * g_state.settings_.spacing_};
        EntityId rootEntity = IREntity::createEntity(
            C_LocalTransform{originOffset},
            C_VoxelSetNew{size, color, true},
            C_Modifiers{}
        );
        if (g_state.settings_.mode_ == PerfGridMode::HollowSet) {
            auto setOpt = IREntity::getComponentOptional<C_VoxelSetNew>(rootEntity);
            if (setOpt.has_value()) {
                C_VoxelSetNew &voxelSet = *setOpt.value();
                voxelSet.deactivateAll();
                // Reactivate only the cube's six bounding faces.
                voxelSet.fillPlane(0, 0, color);
                voxelSet.fillPlane(0, n - 1, color);
                voxelSet.fillPlane(1, 0, color);
                voxelSet.fillPlane(1, n - 1, color);
                voxelSet.fillPlane(2, 0, color);
                voxelSet.fillPlane(2, n - 1, color);
            }
        }
        return;
    }

    for (int z = 0; z < n; ++z) {
        for (int y = 0; y < n; ++y) {
            for (int x = 0; x < n; ++x) {
                vec3 pos = positionForCell(x, y, z);
                const Color color = colorForCell(x, y, z, n);
                const int cellIndex = (z * n + y) * n + x;
                // --wave-freeze: bake the phase-0 offset into the spawn
                // position and skip attaching C_PeriodicIdle, so the cell
                // never moves. A --moving-fraction cell keeps the live wave.
                const bool frozenCell = g_state.staticFixture_.waveFreeze_ &&
                                        !(g_state.staticFixture_.movingStride_ > 0 &&
                                          cellIndex % g_state.staticFixture_.movingStride_ == 0);
                if (frozenCell) {
                    pos += waveFreezeOffset(x, y, z);
                }
                const vec3 ghostPose = pos;
                if (g_state.fog_.fogGhostHeavy_ || g_state.fog_.fogGhostHeavyHide_) {
                    pos.x += 4096.0f;
                }

                if (g_state.settings_.mode_ == PerfGridMode::VoxelSet) {
                    EntityId cellEntity;
                    if (frozenCell && g_state.staticFixture_.staticCells_) {
                        cellEntity = IREntity::createEntity(
                            C_LocalTransform{pos},
                            C_VoxelSetNew{ivec3(1, 1, 1), color, false},
                            C_Modifiers{},
                            C_Static{}
                        );
                    } else if (frozenCell) {
                        cellEntity = IREntity::createEntity(
                            C_LocalTransform{pos},
                            C_VoxelSetNew{ivec3(1, 1, 1), color, false},
                            C_Modifiers{}
                        );
                    } else {
                        cellEntity = IREntity::createEntity(
                            C_LocalTransform{pos},
                            C_VoxelSetNew{ivec3(1, 1, 1), color, false},
                            makeWaveIdle(x, y, z),
                            C_Modifiers{}
                        );
                    }
                    // Cross-set face occupancy: single-voxel sets can't see
                    // their grid neighbors, so without this every interior
                    // voxel reports all six faces exposed and the compact
                    // pass rasters the full n³ volume instead of the ~6n²
                    // shell. Worse than the perf cost: under residual yaw the
                    // per-axis scatter composites those covered-face quads
                    // against the true surface at exact-tie depths (a
                    // half-integer-centered grid's same-voxel face planes
                    // share their lattice origin), and the tie resolution
                    // alternates per cell — the chevron shading stipple. The
                    // lattice is known analytically here, so stamp the
                    // occluded bits directly. Valid only while the cells
                    // actually touch (spacing 1.0) and stay touching: the
                    // rigid wave moves the whole block in phase, and a zero
                    // amplitude is static in either mode. An ACTIVE (or
                    // frozen) per-cell wave shears neighbors apart, where a
                    // stale mask would carve holes — those configurations
                    // stay unstamped.
                    const bool alwaysTouching = g_state.settings_.waveMode_ == WaveMode::Rigid ||
                                                g_state.settings_.waveAmplitude_ == 0.0f;
                    if (alwaysTouching && IRMath::abs(g_state.settings_.spacing_ - 1.0f) < 1e-4f) {
                        std::uint8_t occluded = 0;
                        if (x > 0)
                            occluded |= VoxelFlags::kFaceOccludedNegX;
                        if (x + 1 < n)
                            occluded |= VoxelFlags::kFaceOccludedPosX;
                        if (y > 0)
                            occluded |= VoxelFlags::kFaceOccludedNegY;
                        if (y + 1 < n)
                            occluded |= VoxelFlags::kFaceOccludedPosY;
                        if (z > 0)
                            occluded |= VoxelFlags::kFaceOccludedNegZ;
                        if (z + 1 < n)
                            occluded |= VoxelFlags::kFaceOccludedPosZ;
                        auto cellSet = IREntity::getComponentOptional<C_VoxelSetNew>(cellEntity);
                        if (cellSet.has_value()) {
                            cellSet.value()->voxels_[0].flags_ |= occluded;
                            cellSet.value()->markPoolRecordsChanged(0, 1);
                        }
                    }
                    if (g_state.staticFixture_.staticCycle_ &&
                        cellIndex % kStaticCycleStride == 0) {
                        g_state.staticFixture_.staticCycleCells_.push_back(cellEntity);
                    }
                    if (g_state.fog_.fogReveal_) {
                        IRPrefab::Fog::setEntityRevealGoverned(cellEntity);
                        if (g_state.fog_.fogGhostHeavy_) {
                            IRPrefab::Fog::setHiddenPolicy(cellEntity, FogHiddenPolicy::GHOST);
                            auto &fog = IREntity::getComponent<C_FogRevealed>(cellEntity);
                            fog.ghostHeld_ = true;
                            auto &ghost = IREntity::getComponent<C_FogGhost>(cellEntity);
                            ghost.pose_.translation_ = ghostPose;
                            ghost.valid_ = true;
                            IREntity::getComponent<C_VoxelSetNew>(cellEntity).ghostHeld_ = true;
                        }
                    }
                } else {
                    if (frozenCell && g_state.staticFixture_.staticCells_) {
                        IREntity::createEntity(
                            C_LocalTransform{pos},
                            makeFogGovernedBox(color),
                            C_FogRevealed{},
                            C_Modifiers{},
                            C_Static{}
                        );
                    } else if (frozenCell) {
                        IREntity::createEntity(
                            C_LocalTransform{pos},
                            makeFogGovernedBox(color),
                            C_FogRevealed{},
                            C_Modifiers{}
                        );
                    } else {
                        IREntity::createEntity(
                            C_LocalTransform{pos},
                            makeFogGovernedBox(color),
                            C_FogRevealed{},
                            makeWaveIdle(x, y, z),
                            C_Modifiers{}
                        );
                    }
                }
            }
        }
    }
}

void configureFogLosFixture() {
    for (const auto &[center, size] :
         {std::pair{kFogLosTerrainCenter, kFogLosTerrainSize},
          std::pair{kFogLosWallCenter, kFogLosWallSize}}) {
        IREntity::createEntity(
            C_LocalTransform{center},
            C_ShapeDescriptor{IRRender::ShapeType::BOX, size, Color{110, 120, 110, 255}},
            C_FogField{},
            C_LightBlocker{true, false, 1.0f}
        );
    }
    IRPrefab::Fog::clearVisionCircles();
    for (int i = 0; i < IRComponents::kMaxFogVisionCircles; ++i) {
        // Half-step offset: no source stands on the wall, and every disc crosses it.
        const float angle = IRMath::kTwoPi * (static_cast<float>(i) + 0.5f) /
                            static_cast<float>(IRComponents::kMaxFogVisionCircles);
        const int slot = IRPrefab::Fog::addVisionCircle(
            kFogLosRingRadius * IRMath::cos(angle),
            kFogLosRingRadius * IRMath::sin(angle),
            kFogLosRadius,
            1.0f,
            kFogLosObserverZ,
            0.5f
        );
        if (g_state.fog_.fogLos_ == FogLosFixture::ENABLED) {
            IRPrefab::Fog::setVisionCircleLineOfSight(slot, kFogLosEyeHeight);
        }
    }
}

// One-shot witness that the --fog-los fixture occludes: after the first
// published build, count each gated source's in-disc terrain-top cells the
// field hides and shows.
void logFogLosWitness() {
    if (g_state.fog_.fogLos_ != FogLosFixture::ENABLED || ++g_state.fog_.fogLosProbeFrame_ != 30) {
        return;
    }
    auto fog = IREntity::getComponentOptional<IRComponents::C_CanvasFogOfWar>(
        IRRender::getActiveCanvasEntity()
    );
    if (!fog.has_value()) {
        return;
    }
    const IRComponents::C_CanvasFogOfWar &canvasFog = **fog;
    const IRComponents::FogLosColumnField field = canvasFog.losField();
    const float terrainTop = kFogLosTerrainCenter.z - kFogLosTerrainSize.z * 0.5f;
    for (int i = 0; i < canvasFog.losPublishedObservers_.visionCircleCount_; ++i) {
        const vec4 circle = canvasFog.losPublishedObservers_.visionCircles_[i];
        int hidden = 0;
        int shown = 0;
        for (int y = -64; y < 64; ++y) {
            for (int x = -64; x < 64; ++x) {
                if (IRMath::length(vec2(x, y) - vec2(circle)) > circle.z) {
                    continue;
                }
                const float visibility = IRPrefab::Fog::losVisibility(
                    field,
                    canvasFog.losPublishedObservers_,
                    i,
                    vec3(static_cast<float>(x), static_cast<float>(y), terrainTop)
                );
                ++(visibility > 0.0f ? shown : hidden);
            }
        }
        IR_LOG_INFO("FOG-LOS-WITNESS source={} visible={} occluded={}", i, shown, hidden);
    }
}

// The reveal radius that keeps every grid voxel inside revealed columns: the
// half-diagonal of the grid's XY extent plus one, never below 128, so a large
// grid keeps rendering every voxel now that unexplored columns cull.
int gridRevealRadius() {
    const float extent =
        static_cast<float>(g_state.settings_.gridSize_) * g_state.settings_.spacing_;
    const float halfDiagonal = IRMath::kSqrt2 * extent * 0.5f;
    return IRMath::max(128, static_cast<int>(IRMath::ceil(halfDiagonal)) + 1);
}

// The camera pan that centres world column @p cell (the pan is the negated
// iso projection of the point).
vec2 cameraIsoCentredOn(ivec2 cell) {
    return -IRMath::pos3DtoPos2DIso(vec3(cell.x, cell.y, 0));
}

// Drops every resident fog region to disk: two eviction passes over a keep
// rectangle no region intersects (the first clears the access bits the
// reveals set, the second evicts).
void evictAllFogRegions() {
    auto &fog =
        IREntity::getComponent<IRComponents::C_CanvasFogOfWar>(IRRender::getActiveCanvasEntity());
    constexpr int kFarChunk = std::numeric_limits<int>::max() / 2;
    for (int pass = 0; pass < 2; ++pass) {
        fog.field_->evict(ivec2(kFarChunk), ivec2(kFarChunk));
    }
}

// Populates the --fog-world-pan-persist save: the band along the pan path,
// or the two teleport discs, saved and evicted so measurement starts cold.
void populateFogWorldPanSave() {
    if (g_state.fog_.fogTeleport_) {
        IRPrefab::Fog::revealRadius(0, 0, kFogTeleportRadius);
        IRPrefab::Fog::revealRadius(kFogTeleportPoseB.x, kFogTeleportPoseB.y, kFogTeleportRadius);
    } else {
        for (int x = 0; x <= kFogWorldPanBandLength; x += kFogWorldPanBandStep) {
            IRPrefab::Fog::revealRadius(x, 0, kFogWorldPanBandRadius);
        }
    }
    const int saved = IRPrefab::Fog::flushToDisk();
    evictAllFogRegions();
    const IRPrefab::Fog::WorldFieldStats stats = IRPrefab::Fog::fieldStats();
    IR_LOG_INFO(
        "FOG-WORLD-PAN-SAVE regions={} evicted={} resident={}",
        saved,
        stats.evictions_,
        stats.residentRegions_
    );
}

// Runs at the render front: advances the pan or the teleport before this
// frame's gather, logging each jump's field statistics (those of the gather
// the previous jump triggered) and accumulating the run's totals.
void driveFogWorldPan() {
    const IRPrefab::Fog::WorldFieldStats stats = IRPrefab::Fog::fieldStats();
    accumulateFogStats(g_state.fog_.fogWorldPanTotals_, stats);
    accumulateFogStats(g_state.fog_.fogTeleportSinceJump_, stats);
    if (g_state.fog_.fogTeleport_) {
        if (g_state.fog_.fogWorldPanFrame_ % kFogTeleportPeriodFrames == 0) {
            if (g_state.fog_.fogTeleportJumps_ > 0) {
                IR_LOG_INFO(
                    "FOG-TELEPORT jump={} probes={} loads={} evictions={}",
                    g_state.fog_.fogTeleportJumps_,
                    g_state.fog_.fogTeleportSinceJump_.probes_,
                    g_state.fog_.fogTeleportSinceJump_.loads_,
                    g_state.fog_.fogTeleportSinceJump_.evictions_
                );
            }
            g_state.fog_.fogTeleportSinceJump_ = {};
            const bool poseB = (g_state.fog_.fogWorldPanFrame_ / kFogTeleportPeriodFrames) % 2 == 1;
            IRRender::setCameraPosition2DIso(
                cameraIsoCentredOn(poseB ? kFogTeleportPoseB : ivec2(0))
            );
            ++g_state.fog_.fogTeleportJumps_;
        }
    } else {
        IRRender::setCameraPosition2DIso(
            cameraIsoCentredOn(ivec2(g_state.fog_.fogWorldPanFrame_ * kFogWorldPanCellsPerFrame, 0))
        );
    }
    ++g_state.fog_.fogWorldPanFrame_;
}

void logFogWorldPanTotals() {
    IR_LOG_INFO(
        "FOG-WORLD-PAN-STATS frames={} jumps={} probes={} loads={} saves={} evictions={}",
        g_state.fog_.fogWorldPanFrame_,
        g_state.fog_.fogTeleportJumps_,
        g_state.fog_.fogWorldPanTotals_.probes_,
        g_state.fog_.fogWorldPanTotals_.loads_,
        g_state.fog_.fogWorldPanTotals_.saves_,
        g_state.fog_.fogWorldPanTotals_.evictions_
    );
}

void addFogRevealCircles() {
    for (int i = 0; i < IRComponents::kMaxFogVisionCircles; ++i) {
        IRPrefab::Fog::addVisionCircle(
            10000.0f + static_cast<float>(i) * 100.0f,
            10000.0f,
            32.0f,
            1.0f,
            0.0f,
            0.5f
        );
    }
}

// Runs at the render front, before this frame's gather.
void driveFogTier() {
    IRPrefab::Fog::clearVisionCircles();
    addFogRevealCircles();
    int fieldTier = 0;
    for (int i = 0; i < kFogTierSources; ++i) {
        const float ring =
            kFogTierInnerRing + kFogTierRingStep * static_cast<float>(i % kFogTierRings);
        const float angle =
            static_cast<float>(i) * IRMath::kTwoPi / kFogTierSources +
            static_cast<float>(g_state.fog_.fogTierFrame_) * kFogTierCellsPerFrame / ring;
        const vec2 centre = vec2(IRMath::cos(angle), IRMath::sin(angle)) * ring;
        if (IRPrefab::Fog::addVisionCircle(centre.x, centre.y, kFogTierRadius) < 0) {
            ++fieldTier;
        }
    }
    if (g_state.fog_.fogTierFrame_ == 0) {
        IR_LOG_INFO(
            "FOG-TIER-PERF analytic={} field={} radius={}",
            IREntity::getComponent<IRComponents::C_CanvasFogOfWar>(
                IRRender::getActiveCanvasEntity()
            )
                .observers_.visionCircleCount_,
            fieldTier,
            kFogTierRadius
        );
    }
    ++g_state.fog_.fogTierFrame_;
}

void configureLightingAndCanvas() {
    EntityId mainCanvas = IRRender::getActiveCanvasEntity();
    const ivec2 canvasSize = IREntity::getComponent<C_TriangleCanvasTextures>(mainCanvas).size_;

    IREntity::setComponent(mainCanvas, C_CanvasAOTexture{canvasSize});
    // Keep C_CanvasSunShadow attached unconditionally — Metal's LIGHTING_TO_TRIXEL
    // asserts the main canvas carries it (slot 4 must be bound). --no-sun-shadows
    // instead flips the global gate below: the bake self-disables
    // (system_bake_sun_shadow_map reads getSunShadowsEnabled()) and the render
    // cull collapses from the shadow-feeder-widened extent to the visible viewport
    // (shadowFeederIsoBounds only widens when enabled), isolating the occlusion
    // cull's capture in the fully-cullable regime (see g_state.render_.noSunShadows_).
    IREntity::setComponent(mainCanvas, C_CanvasSunShadow{canvasSize});
    if (g_state.render_.noSunShadows_) {
        IRRender::setSunShadowsEnabled(false);
    }
    if (g_state.render_.debugOverlay_ != IRRender::DebugOverlayMode::NONE) {
        IRRender::setDebugOverlay(g_state.render_.debugOverlay_);
    }
    IREntity::setComponent(mainCanvas, C_CanvasLightVolume{});
    IRPrefab::Fog::attachToCanvas(mainCanvas);
    if (g_state.fog_.fogWorldPanPersist_) {
        IR_ASSERT(
            IRPrefab::Fog::setPersistenceRoot(kFogWorldPanSaveRoot),
            "the fog world-pan persistence root was refused"
        );
        IRPrefab::Fog::clear();
    }
    if (g_state.fog_.fogLos_ != FogLosFixture::NONE) {
        configureFogLosFixture();
    } else if (g_state.fog_.fogRevealSweep_) {
        driveFogRevealSweep();
    } else if (g_state.fog_.fogGhostSighting_) {
        IRPrefab::Fog::clearVisionCircles();
        IRPrefab::Fog::addVisionCircle(0.0f, 0.0f, 8.0f);
    } else if (g_state.fog_.fogReveal_) {
        IRPrefab::Fog::clearVisionCircles();
        addFogRevealCircles();
    }
    applyFogRevealSurface();

    IRRender::setSunDirection(vec3(0.35f, 0.85f, -0.4f));
    IREntity::createEntity(
        C_LocalTransform{vec3(0.0f, 0.0f, -64.0f)},
        C_LightSource{
            LightType::EMISSIVE,
            Color{90, 200, 255, 255},
            2.0f,
            // Was 180; silently capped at kLightVolumePropagateIterations
            // (32) before the propagate adapted to per-frame max radius.
            // 24 is the smallest value that still reads as the same
            // decorative glow at the demo's default camera zoom, and
            // saves ~25% on per-frame propagate dispatches on Linux/GL
            // where this stage dominates IRPerfGrid's frame budget.
            static_cast<uint8_t>(24)
        }
    );
    if (!g_state.fog_.fogLosUnexplored_ && !g_state.fog_.fogRevealSweep_) {
        IRPrefab::Fog::revealRadius(0, 0, gridRevealRadius());
    }
    if (g_state.fog_.fogWorldPanPersist_) {
        populateFogWorldPanSave();
    }
}

} // namespace

void initSystems();
void initCommands();
void initEntities();
void driveStaticFixtureScript();
bool staticFixtureReady();
void failStaticFixture(const char *what);
void watchStaticFixture();

int main(int argc, char **argv) {
    // Register custom flags, then let init parse common + custom in one pass
    // (--help exits here, pre-window). Read the parsed values back afterwards.
    registerCliArgs();
    IREngine::init(argc, argv);
    readCliArgs();

    IR_LOG_INFO("Starting creation: perf_grid");
    applyConfigTable();
    applyConfigPreset(g_state.cliOverrides_.configPreset_);
    applyCliOverrides();

    // entity_count_override in config.lua overrides grid_size when nonzero
    // and the caller hasn't already set --grid-size explicitly.
    if (!g_state.cliOverrides_.gridSizeSet_) {
        const int eco = IREngine::entityCountOverride();
        if (eco > 0) {
            const int cbrtCount = static_cast<int>(IRMath::cbrt(static_cast<double>(eco)) + 0.5);
            if (cbrtCount > 0) {
                g_state.settings_.gridSize_ = cbrtCount;
                IR_LOG_INFO("entity_count_override={} → grid_size={}", eco, cbrtCount);
            }
        }
    }

    validateSettings();

    if (g_state.autoProfile_.frames_ > 0) {
        IREngine::enableFrameTiming(true);
    }

    initSystems();
    initCommands();
    initEntities();

    auto &fogRevealSettings = IREntity::singleton<IRComponents::C_FogRevealSettings>();
    fogRevealSettings.staggerPeriod_ =
        static_cast<std::uint32_t>(g_state.settings_.fogStaggerPeriod_);
    fogRevealSettings.windowPeriod_ =
        static_cast<std::uint32_t>(g_state.settings_.fogWindowPeriod_);

    if (IREngine::args().getFlag("--count-voxel-winners")) {
        const auto raster = IRSystem::findSystem(IRSystem::VOXEL_TO_TRIXEL_STAGE_1);
        IRSystem::getSystemParams<IRSystem::System<IRSystem::VOXEL_TO_TRIXEL_STAGE_1>>(raster)
            ->countVoxelWinners_ = true;
    }

    if (IREngine::args().getFlag("--no-occlusion-cull")) {
        IRRender::setVoxelOcclusionCullEnabled(false);
    }
    if (g_state.render_.occlusionCull_) {
        IRRender::setVoxelOcclusionCullEnabled(true);
    }
    if (g_state.render_.noPerVoxelOcclusion_) {
        IRRender::setVoxelPerVoxelOcclusionEnabled(false);
    }

    if (IREngine::args().getFlag("--legacy-depth-shadows")) {
        const auto bakeSun = IRSystem::findSystem(IRSystem::BAKE_SUN_SHADOW_MAP);
        IRSystem::getSystemParams<IRSystem::System<IRSystem::BAKE_SUN_SHADOW_MAP>>(bakeSun)
            ->voxelFaceCoverage_ = false;
    }
    // Outside the assert: a release build strips the asserted expression.
    const bool recordPoolConfigured = IRPrefab::SunShadow::configureRecordPoolFromRequest(
        IREngine::args().getInt("--sun-record-capacity"),
        IREngine::args().getInt("--sun-record-ceiling")
    );
    IR_ASSERT(
        recordPoolConfigured,
        "--sun-record-capacity / --sun-record-ceiling need powers of two up to the dispatch limit"
    );

    // Called after initSystems(), so VOXEL_TO_TRIXEL_STAGE_1 exists for the
    // setter's IRSystem::findSystem resolution (before that there is nothing to
    // bind to and the call is a silent no-op).
    if (g_state.render_.feederClassifyPad_ != 0) {
        IRPrefab::SunShadow::setFeederClassifyPadIso(g_state.render_.feederClassifyPad_);
        IR_LOG_WARN(
            "Shadow-feeder CLASSIFY pad set to {} iso texels (--feeder-classify-pad, "
            "#3010). DIAGNOSTIC ONLY: this moves band voxels between the feeder and "
            "visible classifications so the #1740 depth-only skip can be positive-fired. "
            "Captures from this run are NOT comparable to a reference set.",
            g_state.render_.feederClassifyPad_
        );
    }

    IRRender::setCameraPosition2DIso(vec2(0.0f, 0.0f));
    IRRender::setCameraZoom(g_state.settings_.initialZoom_);
    // The default pivot is latched from the surface under the viewport centre
    // on settled frames and falls back to the iso-depth-0 point before the first
    // derive, so an unpinned yaw frames a different part of the world depending
    // on which frames settled: the same yaw, a different view and visible count.
    // The grid is centred on the origin, so pinning there keeps the scene
    // centred at every yaw and makes the view a function of the yaw alone. A
    // driven yaw pins unless --default-pivot asks for the default's behaviour;
    // a static --yaw pins on request.
    const bool drivenYaw =
        g_state.cliOverrides_.yawStep_ != 0.0f || g_state.cliOverrides_.yawFirstFrameSet_;
    if (g_state.cliOverrides_.pivotOrigin_ || (drivenYaw && !g_state.cliOverrides_.defaultPivot_)) {
        IRRender::setRotationPivotFocus(vec3(0.0f));
    }
    IRPrefab::Camera::setYaw(
        g_state.cliOverrides_.yawFirstFrameSet_ ? g_state.cliOverrides_.yawFirstFrame_
                                                : g_state.settings_.initialYaw_
    );
    IR_LOG_INFO(
        "Initial camera zoom: requested={}, actual={}",
        g_state.settings_.initialZoom_,
        IRRender::getCameraZoom().x
    );
    IR_LOG_INFO(
        "Initial camera yaw: requested_rad={:.6f} yaw_deg={:.3f} residual_deg={:.4f}",
        g_state.cliOverrides_.yawFirstFrameSet_ ? g_state.cliOverrides_.yawFirstFrame_
                                                : g_state.settings_.initialYaw_,
        IRPrefab::Camera::getYaw() * 180.0f / IRMath::kPi,
        IRPrefab::Camera::getResidualYaw() * 180.0f / IRMath::kPi
    );

    IREngine::gameLoop();
    return g_state.staticFixture_.staticFixtureExitCode_;
}

void initSystems() {
    // Every UPDATE system runs in its own singleton group. PERIODIC_IDLE
    // carries Concurrency::PARALLEL_FOR and MODIFIER_DECAY fans out inside its
    // whole-node tick, so each drives an inner IRJob::parallelFor that spreads
    // its per-entity work across the whole worker pool. Neither can share a
    // multi-system parallel group: its inner parallelFor would be asked to
    // fan out from a worker thread, which
    // SystemManager::validateAllPipelineGroups rejects at boot (PARALLEL_FOR,
    // or the MainThread tag MODIFIER_DECAY carries). Per-system
    // data-parallelism supersedes task-parallel co-execution. The groups run in order as a
    // producer→consumer chain: PERIODIC_IDLE_POSITION_OFFSET reads C_PeriodicIdle (after
    // PERIODIC_IDLE), then PROPAGATE_TRANSFORM composes C_WorldTransform, which the fog reveal
    // systems read. UPDATE_VOXEL_SET_CHILDREN copies that transform into the pool in RENDER, so
    // it runs once per rendered frame however many fixed updates the frame ran.
    std::vector<std::vector<IRSystem::SystemId>> updateGroups;
    if (g_state.staticFixture_.staticCycle_ || g_state.staticFixture_.recolorEveryUpdate_) {
        updateGroups.push_back({IRSystem::createSystem<C_Name>(
            "StaticFixtureScript",
            [](C_Name &) {},
            []() { driveStaticFixtureScript(); }
        )});
    }
    const std::vector<std::vector<IRSystem::SystemId>> transformGroups = {
        {IRSystem::createSystem<IRSystem::PERIODIC_IDLE>()},
        {IRSystem::createSystem<IRSystem::MODIFIER_DECAY>()},
        {IRSystem::createSystem<IRSystem::PERIODIC_IDLE_POSITION_OFFSET>()},
        {IRSystem::createSystem<IRSystem::PROPAGATE_TRANSFORM>()},
    };
    updateGroups.insert(updateGroups.end(), transformGroups.begin(), transformGroups.end());
    for (IRSystem::SystemId id : IRPrefab::Fog::revealSystems()) {
        updateGroups.push_back({id});
    }
    g_state.fog_.fogRevealEvalId_ = IRSystem::findSystem(IRSystem::FOG_REVEAL_EVAL);
    IRSystem::registerPipelineGroups(IRTime::Events::UPDATE, updateGroups);
    IRSystem::registerPipeline(
        IRTime::Events::INPUT,
        {IRSystem::createSystem<IRSystem::INPUT_KEY_MOUSE>()}
    );

    // PERF_STATS_OVERLAY implicitly enables both timing histograms at
    // beginTick (see system_perf_stats_overlay.hpp). The flip runs every
    // frame, so disabling either flag has no effect while PERF_STATS_OVERLAY
    // is in the pipeline; remove the system from the pipeline to disable
    // timing collection.

    std::list<IRSystem::SystemId> renderPipeline = IRPrefab::Camera::standardControlSystems();
    renderPipeline.insert(
        renderPipeline.end(),
        {
            IRSystem::createSystem<IRSystem::RENDERING_VELOCITY_2D_ISO>(),
            // Once per rendered frame, ahead of every reader of pool positions.
            IRSystem::createSystem<IRSystem::UPDATE_VOXEL_SET_CHILDREN>(),
            IRSystem::createSystem<IRSystem::BUILD_LIGHT_OCCLUSION_GRID>(),
            IRSystem::createSystem<IRSystem::FOG_LOS_BUILD>(),
            IRSystem::createSystem<IRSystem::VOXEL_TO_TRIXEL_STAGE_1>(),
            IRSystem::createSystem<IRSystem::SHAPES_TO_TRIXEL>(),
            IRSystem::createSystem<IRSystem::COMPUTE_VOXEL_AO>(),
            // Per-axis voxel sun-shadow casting under continuous Z-yaw:
            // resolves the three per-axis voxel canvases into a screen-space
            // depth the bake casts through its cardinal path. No-ops at a
            // cardinal — matches ir_voxel_yaw/main.cpp's wiring.
            IRSystem::createSystem<IRSystem::RESOLVE_PER_AXIS_SCREEN_DEPTH>(),
            // Hi-Z max-depth mip chain over the (now final) distance texture,
            // for next frame's voxel occlusion cull. Produces
            // only — renders unchanged.
            IRSystem::createSystem<IRSystem::COMPUTE_DISTANCE_HIZ>(),
            IRSystem::createSystem<IRSystem::BAKE_SUN_SHADOW_MAP>(),
            IRSystem::createSystem<IRSystem::COMPUTE_SUN_SHADOW>(),
            IRSystem::createSystem<IRSystem::COMPUTE_LIGHT_VOLUME>(),
            IRSystem::createSystem<IRSystem::LIGHTING_TO_TRIXEL>(),
            IRSystem::createSystem<IRSystem::FOG_TO_TRIXEL>(),
        }
    );
    // PERF_STATS_OVERLAY mutates the C_TextSegment of its tracked entity;
    // TEXT_TO_TRIXEL rasterizes the text onto the GUI canvas; the canvas
    // is composited into the framebuffer by TRIXEL_TO_FRAMEBUFFER. Order
    // must be overlay → text → trixel-to-fb for the HUD to land on
    // screen — matches the lighting demo wiring. --no-overlay drops it so a
    // captured frame is deterministic (the HUD's live timing text is otherwise
    // run-variant, defeating a bit-identical cull-on vs cull-off compare).
    if (!g_state.render_.noOverlay_) {
        renderPipeline.push_back(IRSystem::createSystem<IRSystem::PERF_STATS_OVERLAY>());
    }
    renderPipeline.insert(
        renderPipeline.end(),
        {
            IRSystem::createSystem<IRSystem::TEXT_TO_TRIXEL>(),
            IRSystem::createSystem<IRSystem::TRIXEL_TO_FRAMEBUFFER>(),
            IRSystem::createSystem<IRSystem::FRAMEBUFFER_TO_SCREEN>(),
            IRSystem::createSystem<IRSystem::GUI_CANVAS_TO_SCREEN>(),
        }
    );

    // Composite-depth probe — registered only with --depth-probe so a
    // flagless run adds no system. Runs after the framebuffer composite and logs
    // the depth-test winner at the requested pixel each frame.
    if (g_state.cliOverrides_.depthProbeSet_) {
        const ivec2 probePixel = g_state.cliOverrides_.depthProbePixel_;
        renderPipeline.push_back(
            IRSystem::createSystem<C_Camera>(
                "DepthProbe",
                [](C_Camera &) {},
                [probePixel]() { IRPrefab::DepthProbe::logCompositeDepth(probePixel); }
            )
        );
    }

    // The orbit advances once per rendered frame at the render front, so the
    // circles are current before the frame's UPDATE verdicts and raster.
    if (g_state.fog_.fogRevealSweep_) {
        renderPipeline.push_front(
            IRSystem::createSystem<C_Camera>(
                "FogRevealSweepTick",
                [](C_Camera &) {},
                []() { driveFogRevealSweep(); }
            )
        );
    }

    // Stepped per rendered frame, not per second, so every run of a sweep
    // renders the same poses whatever its frame time, and as an absolute yaw so
    // the pose of frame N carries no accumulated rounding. It runs after the
    // frame's render systems: the yaw it sets is the next frame's, which is also
    // how --yaw-first-frame gives frame 1 a pose of its own.
    if (g_state.cliOverrides_.yawStep_ != 0.0f || g_state.cliOverrides_.yawFirstFrameSet_ ||
        g_state.cliOverrides_.captureFrame_ > 0) {
        renderPipeline.push_back(
            IRSystem::createSystem<C_Camera>(
                "YawSweep",
                [](C_Camera &) {},
                []() {
                    ++g_state.yawRamp_.sweepFrames_;
                    if (g_state.yawRamp_.sweepFrames_ == g_state.cliOverrides_.captureFrame_) {
                        IRVideo::requestScreenshot();
                    }
                    if (g_state.cliOverrides_.yawStep_ != 0.0f ||
                        g_state.cliOverrides_.yawFirstFrameSet_) {
                        IRPrefab::Camera::setYaw(
                            g_state.settings_.initialYaw_ +
                            static_cast<float>(g_state.yawRamp_.sweepFrames_) *
                                g_state.cliOverrides_.yawStep_
                        );
                    }
                }
            )
        );
    }

    if (g_state.autoProfile_.frames_ > 0) {
        IRSystem::SystemId autoProfileId = IRSystem::createSystem<C_Name>(
            "AutoProfile",
            [](C_Name &) {},
            []() {
                // A static-resident fixture's profile window opens once the
                // usual warm-up has passed and the fixture is ready, so every
                // frame the report covers is a settled frame.
                if (g_state.staticFixture_.staticFixture_ &&
                    !g_state.staticFixture_.staticWindowOpen_) {
                    if (g_state.staticFixture_.staticFixtureFrames_ <
                            g_state.autoProfile_.frames_ / 4 ||
                        !staticFixtureReady()) {
                        if (g_state.staticFixture_.staticFixtureFrames_ >
                            kStaticFixtureMaxWarmupFrames) {
                            failStaticFixture("the profile window");
                        }
                        return;
                    }
                    g_state.staticFixture_.staticWindowOpen_ = true;
                    g_state.staticFixture_.staticWindowOpening_ = true;
                    g_state.autoProfile_.count_ = 0;
                    // The window replays the sweep from its first pose, so
                    // it covers the poses the same command covers when no
                    // fixture delays it.
                    g_state.yawRamp_.sweepFrames_ = 0;
                    if (g_state.cliOverrides_.yawStep_ != 0.0f ||
                        g_state.cliOverrides_.yawFirstFrameSet_) {
                        IRPrefab::Camera::setYaw(g_state.settings_.initialYaw_);
                    }
                    return;
                }
                ++g_state.autoProfile_.count_;
                // Discard the first quarter of the window as warmup — shader
                // compile, first-touch allocation and the GPU timer-query ramp
                // all land there. The single-frame dump below was implicitly
                // post-warmup by reading only the final frame; the mean has to
                // exclude the cold prefix explicitly to match it.
                if (g_state.autoProfile_.count_ > g_state.autoProfile_.frames_ / 4) {
                    const auto &cpuThisFrame = IRProfile::cpuFrameHistogram();
                    g_state.autoProfile_.frameTime_.add(IRTime::renderFrameTimeMs());
                    for (std::size_t i = 0; i < kAutoProfileCpuScopeCount; ++i) {
                        g_state.autoProfile_.cpu_[i].add(
                            cpuThisFrame.lastFrameMs(kAutoProfileCpuScopes[i])
                        );
                    }
                    const auto *reveal =
                        IRSystem::getSystemParams<IRSystem::System<IRSystem::FOG_REVEAL_EVAL>>(
                            g_state.fog_.fogRevealEvalId_
                        );
                    const std::uint32_t restamped = reveal->restampedVoxelsLastFrame_;
                    g_state.autoProfile_.restamp_.add(static_cast<double>(restamped));
                    g_state.autoProfile_.restampMax_ =
                        IRMath::max(g_state.autoProfile_.restampMax_, restamped);
                    const std::uint32_t evaluated = reveal->evaluatedSubjectsLastUpdate_;
                    g_state.autoProfile_.fogEvaluated_.add(static_cast<double>(evaluated));
                    g_state.autoProfile_.fogEvaluatedMax_ =
                        IRMath::max(g_state.autoProfile_.fogEvaluatedMax_, evaluated);
                }
                if (g_state.autoProfile_.count_ >= g_state.autoProfile_.frames_) {
                    IR_LOG_INFO(
                        "Auto-profile: {} frames collected, exiting",
                        g_state.autoProfile_.frames_
                    );
                    if (IREngine::args().getFlag("--sun-face-index-probe")) {
                        const std::string path = "sun-face-index-profile.csv";
                        // IR_LOG_INFO compiles out in Release; the write must stay outside it.
                        const bool written = IRPrefab::SunShadow::writeSourceFaceIndexProbe(path);
                        IR_LOG_INFO("sun-face-index-probe: path={} written={}", path, written);
                    }
                    if (g_state.fog_.fogWorldPan_ || g_state.fog_.fogTeleport_) {
                        logFogWorldPanTotals();
                    }
                    // Dump the last completed frame's CPU + GPU per-stage
                    // ms so PR bodies can quote concrete before/after numbers
                    // without screenshotting the HUD. Single-frame value, but
                    // representative at the steady state perf_grid settles
                    // into after warmup.
                    const auto &cpu = IRProfile::cpuFrameHistogram();
                    const auto &gpu = IRRender::gpuStageTiming();
                    IR_LOG_INFO(
                        "Auto-profile stats — FPS:{:.1f} frame:{:.3f}ms",
                        IRTime::renderFps(),
                        IRTime::renderFrameTimeMs()
                    );
                    // The lines above are n=1. These are the ones a perf gate
                    // should quote: mean over every post-warmup frame in the
                    // window, with the spread that makes two arms separable or
                    // not.
                    IR_LOG_INFO(
                        "Auto-profile mean — frame:{:.3f}ms sd:{:.3f} n:{}",
                        g_state.autoProfile_.frameTime_.mean(),
                        g_state.autoProfile_.frameTime_.stddev(),
                        g_state.autoProfile_.frameTime_.count_
                    );
                    IR_LOG_INFO(
                        "FOG-RESTAMP voxels={:.1f} sd={:.1f} max={} n={}",
                        g_state.autoProfile_.restamp_.mean(),
                        g_state.autoProfile_.restamp_.stddev(),
                        g_state.autoProfile_.restampMax_,
                        g_state.autoProfile_.restamp_.count_
                    );
                    std::printf(
                        "FOG-EVALUATED subjects=%.1f sd=%.1f max=%u n=%u\n",
                        g_state.autoProfile_.fogEvaluated_.mean(),
                        g_state.autoProfile_.fogEvaluated_.stddev(),
                        g_state.autoProfile_.fogEvaluatedMax_,
                        g_state.autoProfile_.fogEvaluated_.count_
                    );
                    for (std::size_t i = 0; i < kAutoProfileCpuScopeCount; ++i) {
                        IR_LOG_INFO(
                            "Auto-profile mean CPU — {}:{:.3f}ms sd:{:.3f} n:{}",
                            kAutoProfileCpuScopes[i],
                            g_state.autoProfile_.cpu_[i].mean(),
                            g_state.autoProfile_.cpu_[i].stddev(),
                            g_state.autoProfile_.cpu_[i].count_
                        );
                    }
                    IR_LOG_INFO(
                        "Auto-profile CPU — voxelStage1:{:.3f} voxelStage2:{:.3f} "
                        "voxelCompact:{:.3f} input:{:.3f} update:{:.3f} render:{:.3f}",
                        cpu.lastFrameMs("voxelStage1"),
                        cpu.lastFrameMs("voxelStage2"),
                        cpu.lastFrameMs("voxelCompact"),
                        cpu.lastFrameMs("input"),
                        cpu.lastFrameMs("update"),
                        cpu.lastFrameMs("render")
                    );
                    // Self-describing per-scope dump: every IR_PROFILE_SCOPE
                    // that ran last frame, sorted by total ms descending. Lets
                    // a profiling pass localize cost inside a system tick
                    // without re-editing this hard-coded list each time.
                    {
                        std::vector<std::pair<std::string_view, double>> scopes;
                        for (const auto &[name, stats] : cpu.lastFrame()) {
                            scopes.emplace_back(name, stats.totalMs_);
                        }
                        std::sort(scopes.begin(), scopes.end(), [](const auto &a, const auto &b) {
                            return a.second > b.second;
                        });
                        for (const auto &[name, ms] : scopes) {
                            IR_LOG_INFO("Auto-profile CPU-scope — {}: {:.3f}ms", name, ms);
                        }
                    }
                    // Last completed samples are per dispatch scope, not whole-frame totals.
                    IR_LOG_INFO(
                        "Auto-profile GPU — canvasClear:{:.3f} voxelCompact:{:.3f} "
                        "voxelStage1:{:.3f} voxelCardinalOcclusion:{:.3f} "
                        "voxelCardinalElect:{:.3f} voxelStage2:{:.3f}",
                        gpu.canvasClearMs_,
                        gpu.voxelCompactMs_,
                        gpu.voxelStage1Ms_,
                        gpu.voxelCardinalOcclusionMs_,
                        gpu.voxelCardinalElectMs_,
                        gpu.voxelStage2Ms_
                    );
                    IRWindow::closeWindow();
                }
            }
        );
        renderPipeline.push_back(autoProfileId);
    }

    if (g_state.autoProfile_.warmupFrames_ > 0) {
        IRVideo::AutoScreenshotConfig cfg{};
        cfg.warmupFrames_ = g_state.autoProfile_.warmupFrames_;
        cfg.settleFrames_ = 3;
        if (IREngine::args().getFlag("--occlusion-motion")) {
            IRVideo::setAutoScreenshotShots(cfg, kOcclusionMotionShots);
            cfg.settleFrames_ = 1;
        } else if (g_state.cliOverrides_.yawRamp_) {
            buildYawRampShots();
            cfg.shots_ = g_state.yawRamp_.shots_.data();
            cfg.numShots_ = static_cast<int>(g_state.yawRamp_.shots_.size());
            // The tiered set steps a few degrees within each cardinal region but
            // jumps ~70° between regions; a generous settle keeps the iterative
            // lighting (light volume / AO / sun-shadow) converged across those
            // jumps and lets the per-axis allocation gate settle to the pose's
            // true render path before capture (see buildYawRampShots above).
            cfg.settleFrames_ = 16;
            // Measure each pose's actual render path at the settled frame.
            cfg.onCaptureFrame_ = &logRampPose;
        } else if (g_state.settings_.mode_ == PerfGridMode::Gallery) {
            IRVideo::setAutoScreenshotShots(cfg, kGalleryShots);
            // Same rationale as the yaw ramp: consecutive shots step yaw, so
            // give the iterative lighting time to converge before capture.
            cfg.settleFrames_ = 12;
        } else {
            IRVideo::setAutoScreenshotShots(cfg, kShots);
            if (g_state.render_.feederClassifyPadSet_ ||
                IREngine::args().getFlag("--sun-bake-footprint-probe")) {
                cfg.onCaptureFrame_ = &logDefaultShotDiagnostics;
            }
        }
        renderPipeline.push_back(IRVideo::createAutoScreenshotSystem(cfg));
    }

    if (g_state.staticFixture_.waveFreeze_ || g_state.staticFixture_.recolorEveryUpdate_) {
        renderPipeline.push_front(
            IRSystem::createSystem<C_Name>(
                "StaticFixtureWatch",
                [](C_Name &) {},
                []() { watchStaticFixture(); }
            )
        );
    }

    if (g_state.fog_.fogLos_ == FogLosFixture::ENABLED) {
        renderPipeline.push_front(
            IRSystem::createSystem<C_Name>(
                "FogLosWitness",
                [](C_Name &) {},
                []() { logFogLosWitness(); }
            )
        );
    }
    if (g_state.fog_.fogWorldPan_ || g_state.fog_.fogTeleport_) {
        renderPipeline.push_front(
            IRSystem::createSystem<C_Name>(
                "FogWorldPanDrive",
                [](C_Name &) {},
                []() { driveFogWorldPan(); }
            )
        );
    }
    if (g_state.fog_.fogTier_) {
        renderPipeline.push_front(
            IRSystem::createSystem<C_Name>(
                "FogTierDrive",
                [](C_Name &) {},
                []() { driveFogTier(); }
            )
        );
    }
    IRSystem::registerPipeline(IRTime::Events::RENDER, renderPipeline);
}

void initCommands() {
    IRPrefab::Camera::registerStandardKeyboardCommands();
    IRCommand::registerCaptureCommands();
}

// Once per fixed update, ahead of every other UPDATE system.
void driveStaticFixtureScript() {
    ++g_state.staticFixture_.staticFixtureUpdates_;
    if (g_state.staticFixture_.recolorEveryUpdate_) {
        IREntity::forEachComponent<C_VoxelSetNew>([](C_VoxelSetNew &set) {
            if (set.numVoxels_ > 0) {
                set.changeVoxelColorAll(set.voxels_[0].color_);
            }
        });
    }
    if (!g_state.staticFixture_.staticCycle_) {
        return;
    }
    if (g_state.staticFixture_.staticFixtureUpdates_ == kStaticCycleThawUpdate) {
        for (EntityId cell : g_state.staticFixture_.staticCycleCells_) {
            IRPrefab::Static::thaw(cell);
        }
    } else if (g_state.staticFixture_.staticFixtureUpdates_ == kStaticCycleMoveUpdate) {
        for (EntityId cell : g_state.staticFixture_.staticCycleCells_) {
            IREntity::getComponent<C_LocalTransform>(cell).translation_.z +=
                2.0f * g_state.settings_.spacing_;
            if (g_state.staticFixture_.staticCells_) {
                IRPrefab::Static::freeze(cell);
            }
        }
    }
}

bool staticFixtureScriptFinished() {
    return !g_state.staticFixture_.staticCycle_ ||
           g_state.staticFixture_.staticFixtureUpdates_ >= kStaticCycleMoveUpdate;
}

// The cache debt gate 3 reads, from each pool that owns it: queued position
// ranges, cull chunks pending for either cache, and stale world boxes the
// light occlusion grid has yet to refresh. Settlement can finish while this
// is still being paid. Read at the end of a rendered frame.
struct StaticCacheDebt {
    std::size_t positionRanges_ = 0;
    std::size_t cardinalChunks_ = 0;
    std::size_t worldChunks_ = 0;

    bool paid() const {
        return positionRanges_ == 0 && cardinalChunks_ == 0 && worldChunks_ == 0;
    }
};

StaticCacheDebt staticCacheDebt() {
    StaticCacheDebt debt;
    IREntity::forEachComponent<C_VoxelPool>([&debt](const C_VoxelPool &pool) {
        const C_VoxelPool::CullDebt cull = pool.pendingCullDebt();
        debt.positionRanges_ += pool.getPendingPositionRanges().size();
        debt.cardinalChunks_ += cull.cardinalChunks_;
        debt.worldChunks_ += cull.worldChunks_;
    });
    return debt;
}

// True once the fixture's script has run and every static cell has settled.
bool staticFixtureSettled() {
    return staticFixtureScriptFinished() && IRPrefab::Static::stats().settling_ == 0;
}

// The start condition of a profile window and of the static cycle's first
// capture: settled and, for a fixture with static cells, the cache debt is
// paid. An all-dynamic arm is held to settlement alone: its cells notify
// their writes on every frame, so its light occlusion grid always has stale
// world boxes.
bool staticFixtureReady() {
    return staticFixtureSettled() &&
           (!g_state.staticFixture_.staticCells_ || staticCacheDebt().paid());
}

void failStaticFixture(const char *what) {
    const IRPrefab::Static::Stats stats = IRPrefab::Static::stats();
    const StaticCacheDebt debt = staticCacheDebt();
    std::fprintf(
        stderr,
        "IRPerfGrid: static-resident fixture not ready at %s: settling=%llu updates=%d "
        "queued_position_ranges=%zu pending_cardinal_chunks=%zu stale_world_chunks=%zu\n",
        what,
        static_cast<unsigned long long>(stats.settling_),
        g_state.staticFixture_.staticFixtureUpdates_,
        debt.positionRanges_,
        debt.cardinalChunks_,
        debt.worldChunks_
    );
    g_state.staticFixture_.staticFixtureExitCode_ = 3;
    IRWindow::closeWindow();
}

// Once per rendered frame, at the render front. Restores the promotion cap
// the control lifts while it spawns, and holds every --wave-freeze capture to
// settlement when its first capture begins; the static cycle, the render
// fixture, is held to its full start condition.
void watchStaticFixture() {
    if (g_state.staticFixture_.staticWindowOpening_) {
        g_state.staticFixture_.staticWindowOpening_ = false;
        IREngine::enableFrameTiming(true);
    }
    ++g_state.staticFixture_.staticFixtureFrames_;
    if (g_state.staticFixture_.staticBudgetLifted_ && staticFixtureSettled()) {
        IREntity::singleton<C_StaticSettings>() = C_StaticSettings{};
        g_state.staticFixture_.staticBudgetLifted_ = false;
    }
    if (g_state.autoProfile_.warmupFrames_ > 0 &&
        g_state.staticFixture_.staticFixtureFrames_ == g_state.autoProfile_.warmupFrames_ &&
        !(g_state.staticFixture_.staticCycle_ ? staticFixtureReady() : staticFixtureSettled())) {
        failStaticFixture("the first capture");
    }
}

void initEntities() {
    g_state.staticFixture_.staticCells_ =
        g_state.staticFixture_.waveFreeze_ && !g_state.staticFixture_.noStatic_ &&
        !g_state.fog_.fogGhostHeavy_ && !g_state.fog_.fogGhostHeavyHide_;
    g_state.staticFixture_.staticFixture_ =
        g_state.staticFixture_.waveFreeze_ || g_state.staticFixture_.recolorEveryUpdate_;
    if (g_state.staticFixture_.staticCells_ && g_state.staticFixture_.movingStride_ == 0) {
        // The control and the capture fixture promote their whole population
        // at once and accept one long frame; the mostly-static fixture keeps
        // the default cap.
        IREntity::singleton<C_StaticSettings>().promotionsPerRound_ = 0;
        g_state.staticFixture_.staticBudgetLifted_ = true;
    }
    createGridEntities();
    configureLightingAndCanvas();
}
