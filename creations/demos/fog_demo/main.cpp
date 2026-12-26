// fog_demo — dedicated demo + cross-host smoke coverage for the fog-of-war
// render pass (FOG_TO_TRIXEL). The fog-of-war feature shipped with a render
// pass but no demo of its own; shape_debug carried the only end-to-end fog
// wiring, which made fog regressions invisible once that wiring moved on.
//
// The scene is deliberately small — a flat floor plus a handful of SDF shapes
// — but it exercises ALL THREE fog states so a cross-host (OpenGL vs Metal)
// auto-screenshot diff can catch a per-platform fog discrepancy:
//
//   * VISIBLE   (255) — a reveal circle around the world origin. The shapes
//                       and floor inside it render at full color.
//   * EXPLORED  (128) — a "memory" band of cells just outside the visible
//                       circle, set explicitly with `setCell`. The fog pass
//                       desaturates + darkens these, so the band is the
//                       diagnostic surface for the explored-state shader math.
//   * UNEXPLORED (0)  — everything beyond the band: black.
//
// The three --auto-screenshot shots (zoom 2 / 4 / 8 at origin) frame the
// visible→explored→unexplored boundary at increasing magnification so the
// per-state transitions are sampled at multiple pixel scales.
//
// `--moving-observer` swaps the static grid reveal for a per-frame
// analytic VISION CIRCLE (`Fog::setVisionCircle`) orbiting the origin in
// sub-cell steps. This is the vehicle for inspecting the SMOOTH reveal: the
// disc is evaluated per pixel from the continuous world column, so its edge is
// crisp at render resolution and slides smoothly across voxels (partial-voxel
// reveal) as the float center moves — no grid write, no per-frame texture
// upload, no per-cell popping. The default (no flag) static scene drives the
// VOXELIZED grid reveal instead and owns the committed render-verify refs, so
// the two reveal styles sit side by side in one demo.
//
// `--player-walk` is the detached-player payoff: an SDF pillar "player"
// walks a straight line in sub-voxel per-frame steps while `setVisionCircle`
// keeps its analytic disc centered on the moving float position. Six fixed-
// camera shots capture the glide; flat floor tiles in the player's path resolve
// as partial CRESCENTS at the smooth leading edge — a partial reveal the
// cell-snapped `revealRadius` path cannot produce. This is the proof that the
// smooth reveal tracks a real moving entity with sub-voxel fidelity, not just a
// synthetic orbit.
//
// Fog wiring (canvas component + pipeline position) is faithful to the
// pre-removal shape_debug setup; the rest of the skeleton follows the smaller
// day_cycle demo.

#include "fog_demo_state.hpp"
#include "scenes/ceiling.hpp"
#include "scenes/scenes.hpp"

#include <irreden/ir_args.hpp>
#include <irreden/ir_engine.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_video.hpp>

#include <irreden/render/camera_controls.hpp>

// Scene components.
#include <irreden/common/command_suite_capture.hpp>
#include <irreden/entity/components/component_local_transform.hpp>
#include <irreden/render/components/component_canvas_fog_of_war.hpp>

// Fog driver-side API (revealRadius / setCell) and the BODY reveal systems.
#include <irreden/render/fog_of_war.hpp>
#include <irreden/render/per_axis_surface_lighting.hpp>
#include <irreden/render/fog_reveal_systems.hpp>
#include <irreden/render/pipeline_suite_present.hpp>
#include <irreden/render/pipeline_suite_voxel_update.hpp>
#include <irreden/render/pipeline_suite_world_render.hpp>

// Scene systems.
#include <irreden/render/systems/system_entity_canvas_to_framebuffer.hpp>
#include <irreden/render/systems/system_propagate_canvas_rotation.hpp>
#include <irreden/render/systems/system_fog_to_trixel.hpp>
#include <irreden/render/systems/system_fog_los_build.hpp>
#include <irreden/render/systems/system_framebuffer_to_screen.hpp>
#include <irreden/render/systems/system_lighting_to_trixel.hpp>
#include <irreden/render/systems/system_render_velocity_2d_iso.hpp>
#include <irreden/render/systems/system_shapes_to_trixel.hpp>
#include <irreden/render/systems/system_trixel_to_framebuffer.hpp>
#include <irreden/render/systems/system_update_joint_matrices.hpp>
#include <irreden/render/systems/system_update_voxel_positions_gpu.hpp>
#include <irreden/render/systems/system_voxel_to_trixel.hpp>
#include <irreden/update/systems/system_propagate_transform.hpp>
#include <irreden/voxel/systems/system_rebuild_detached_voxels.hpp>
#include <irreden/voxel/systems/system_update_voxel_set_children.hpp>

#include <array>
#include <cstddef>
#include <cstdio>
#include <list>
#include <vector>

using namespace IRComponents;
using IRMath::vec2;
using IRMath::vec3;
using namespace FogDemo;

namespace {

// Three shots straddling the fog boundary at increasing magnification. All at
// the origin so the visible→explored→unexplored rings stay centered; the
// climbing zoom samples the per-state transitions at multiple pixel scales.
constexpr IRVideo::AutoScreenshotShot kShots[] = {
    {2.0f, vec2(0, 0), 0.0f, "fog_zoom2_origin"},
    {4.0f, vec2(0, 0), 0.0f, "fog_zoom4_origin"},
    {8.0f, vec2(0, 0), 0.0f, "fog_zoom8_origin"},
};

// The demo's one mutable object; its types live in fog_demo_state.hpp.
State g_fogDemo;

constexpr IRVideo::AutoScreenshotShot kOcclusionHighGroundSoftTreatedShots[] = {
    {6.0f, vec2(0, 0), 0.0f, "fog_occlusion_high_ground_soft_treated"},
};
void copyLosBenchLuaVerdicts(sol::table verdicts, std::array<bool, kLosBenchTargetCount> &out) {
    requireFogProbe(
        "FOG-LOS-BENCH",
        verdicts.size() == static_cast<std::size_t>(kLosBenchTargetCount),
        "a Lua arm returned the wrong number of verdicts"
    );
    for (int i = 0; i < kLosBenchTargetCount; ++i) {
        out[static_cast<std::size_t>(i)] = verdicts.get<bool>(i + 1);
    }
}

} // namespace

void probeOcclusionHoles(int shotIndex) {
    FogDemo::probeOcclusionHoles(g_fogDemo, shotIndex);
}

void probeExploredDecay(int shotIndex) {
    FogDemo::probeExploredDecay(g_fogDemo, shotIndex);
}

void probeGhostPolicy(int shotIndex) {
    FogDemo::probeGhostPolicy(g_fogDemo, shotIndex);
}

void probeLightingDensity(int shotIndex) {
    FogDemo::probeLightingDensity(g_fogDemo, shotIndex);
}

void probeWorldPan(int shotIndex) {
    FogDemo::probeWorldPan(g_fogDemo, shotIndex);
}

void probeDepthSlab(int shotIndex) {
    FogDemo::probeDepthSlab(g_fogDemo, shotIndex);
}

void probeManySources(int) {
    FogDemo::probeManySources(g_fogDemo);
}

void probeChannel(int) {
    FogDemo::probeChannel(g_fogDemo);
}

void probeDetachedCanvas(int) {
    FogDemo::probeDetachedCanvas(g_fogDemo);
}

void initSystems();
void initCommands();
void initEntities();

int main(int argc, char **argv) {
    // Register this demo's custom flags on the engine-owned parser BEFORE init;
    // init parses (engine-common args + these flags) as its first action, so
    // --help / --auto-screenshot / --config-preset come for free and --help
    // exits before any window/GL/Metal init.
    IREngine::args().flag(
        "--moving-observer",
        "Per-frame analytic vision circle orbiting the origin (smooth reveal) "
        "instead of the static grid reveal"
    );
    IREngine::args().flag(
        "--player-walk",
        "Walking detached-player marker with a tracking analytic vision circle "
        "(sub-voxel crescent reveal proof); skips the static grid reveal"
    );
    IREngine::args().flag(
        "--edge-zoom",
        "Static analytic vision circle with VOXEL objects straddling its "
        "boundary, zoomed on the cut edge (#2125 filled cross-section); "
        "skips the static grid reveal"
    );
    IREngine::args().flag(
        "--edge-sdf-blocker",
        "Like --edge-zoom but adds an SDF box with C_LightBlocker{blocksLOS_} "
        "straddling the -Y disc arc — its fog-hidden half must cap with the cut "
        "wall, not a black band (#2247 SDF-blocker cut parity)"
    );
    IREngine::args().flag(
        "--detached-edge",
        "Like --edge-zoom but the boundary-straddling object is a world-placed "
        "DETACHED_REVOXELIZE solid (#2127 detached cross-section); skips the "
        "static grid reveal"
    );
    IREngine::args().flag(
        "--detached-body",
        "With --detached-edge, leave the detached canvas untagged so fog adopts it as a "
        "whole BODY at its owner's position"
    );
    IREngine::args().flag(
        "--detached-body-hidden",
        "With --detached-body, move the reveal circle away so the whole detached canvas "
        "is omitted from the composite"
    );
    IREngine::args().flag(
        "--detached-body-no-solid",
        "Capture the hidden detached BODY scene without its solid as a background control"
    );
    IREngine::args().flag(
        "--detached-exempt",
        "At the hidden BODY placement, tag the detached canvas EXEMPT so its whole solid renders"
    );
    IREngine::args().flag(
        "--detached-field-hidden",
        "At the hidden BODY placement, tag the detached canvas FIELD as the z-aware clip control"
    );
    IREngine::args().flag(
        "--edge-smooth",
        "Like --edge-zoom but with a wide soft vision-circle band (#2126 Mode B "
        "smooth cross-section) so the cut wall follows the analytic disc edge"
    );
    IREngine::args().flag(
        "--edge-yaw-sweep",
        "The --edge-zoom cross-section under a continuous camera-yaw sweep "
        "(per-axis rotation route, #2128 P4); implies --edge-zoom"
    );
    IREngine::args().flag(
        "--edge-zcost",
        "XY-radius vision disc with a Z-cost HEIGHT penalty (#2260): a central "
        "tall pillar's base reveals while its top fades past the disc, a low cube "
        "at the same XY stays revealed; skips the static grid reveal"
    );
    IREngine::args().flag(
        "--edge-zcost-asym",
        "Like --edge-zcost but with ASYMMETRIC up/down height costs (#2557): an "
        "up pillar and a mirrored-XY down block at equal |Δz| fade at different "
        "rates; skips the static grid reveal"
    );
    IREngine::args().flag(
        "--edge-zcost-ceiling",
        "Like --edge-zcost but with a penalty-free height BAND + near-radius "
        "up-cost (#2557): matter within the band reveals fully, then cuts off "
        "within ~1 unit past it — a hard ceiling; skips the static grid reveal"
    );
    IREngine::args().flag(
        "--fog-debug-color",
        "Paint fully unexplored matter magenta instead of black; with "
        "--edge-zcost-ceiling, also log FOG-PAINT-PROBE (the central pillar's "
        "painted texel count)"
    );
    IREngine::args().flag(
        "--peraxis-overflow",
        "Add the fog-hidden keep-ring overflow fixture and capture its rotated paint shot"
    );
    IREngine::args().flag(
        "--lighting-density-check",
        "With --auto-screenshot and either --peraxis-overflow or --occlusion=high-ground: "
        "check capped density at subdivisions 8 across rotated/cardinal/resumed zoom-4 shots"
    );
    IREngine::args().flag(
        "--entity-reveal",
        "Fog BODY subjects under the --edge-zcost-ceiling hard ceiling: untagged and "
        "governed voxel pillars and a flagged SDF box render whole at one factor beside "
        "a FIELD control column that clips; logs FOG-BODY-PROBE per body"
    );
    IREngine::args().flag(
        "--entity-reveal-soft-edge",
        "The --entity-reveal scene on a soft-edged disc (edge softness 4), so the "
        "rim pillar's verdict lands inside the hysteresis band; implies --entity-reveal"
    );
    IREngine::args().flag(
        "--ceiling-treatment",
        "Reveal-surface ceiling: a soft disc with a soft ceiling over equal-height centre "
        "and rim FIELD columns and a governed BODY twin, painted the debug colour; logs "
        "FOG-SURFACE-PROBE on the cardinal shot and parks a non-cardinal yaw for the second"
    );
    IREngine::args().number("--ceiling-phase", "Ceiling treatment phase", 0.0f);
    IREngine::args().flag("--ceiling-hard", "Use a hard ceiling with zero fade");
    IREngine::args().flag(
        "--ceiling-shadow-grid",
        "Keep the centre shadow column visible through the grid"
    );
    IREngine::args().flag(
        "--ceiling-shadow",
        "Angled-sun ceiling fixture: cut FIELD columns, a cut-height control, and the BODY "
        "twin; logs FOG-SHADOW-PROBE and captures cardinal plus yaw shots"
    );
    IREngine::args().flag(
        "--ceiling-shadow-curved",
        "--ceiling-shadow with SDF cylinders as the centre FIELD caster and the BODY twin, "
        "exercising the analytic-shape caster bake; one cardinal shot"
    );
    IREngine::args().flag(
        "--reveal-treatment",
        "Enable the canvas reveal-surface treatment (dissolve + cap tone) on the "
        "--ceiling-treatment rows or the --occlusion=high-ground --los-softness band"
    );
    IREngine::args().flag(
        "--ghost-policy",
        "Move governed voxel and shape bodies through the fog rim with GHOST retention"
    );
    IREngine::args().enumValue(
        "--occlusion",
        "Line-of-sight fog scene "
        "(none|ground|high-ground|blocker|blocker-inert|two-sources|flat|ground-los-off|"
        "column-top); overrides every other reveal mode. column-top paints unexplored matter "
        "the debug colour and logs FOG-SURFACE-PROBE on the cardinal shot",
        {"none",
         "ground",
         "high-ground",
         "blocker",
         "blocker-inert",
         "two-sources",
         "flat",
         "ground-los-off",
         "column-top"},
        "none"
    );
    IREngine::args().number(
        "--los-softness",
        "With --occlusion: grade every gated source's line of sight over this clearance "
        "band in world units (0 = the hard gate)",
        kFogLosHardGate
    );
    IREngine::args().flag(
        "--lua-fog-selftest",
        "Drive the engine-owned IRFog binding and verify its observer UBO upload"
    );
    IREngine::args().flag(
        "--los-query-bench",
        "Time the C++ and Lua line-of-sight point queries, per call and captured, over the "
        "--occlusion ground scene; logs FOG-LOS-BENCH rows, then PASS, and exits"
    );
    IREngine::args().flag(
        "--no-sun-shadows",
        "Disable sun shadows: the control arm of a shadow probe, which must then fail"
    );
    IREngine::args().flag(
        "--world-pan",
        "Camera-anchored fog window over a persisted field: reveal a disc at the origin and "
        "one 2400 cells away, then jump between them (reveal, leave, return); paints "
        "unexplored matter the debug colour and logs FOG-WORLD-PAN per shot; overrides every "
        "other reveal mode"
    );
    IREngine::args().flag(
        "--depth-slab",
        "Fog window coverage: a voxel platform inside the camera depth slab near a canvas "
        "corner renders, one far outside the slab under the canvas centre is fogged out; "
        "logs FOG-DEPTH-SLAB per shot; overrides every other reveal mode"
    );
    IREngine::args().flag(
        "--many-sources",
        "Sixteen static vision sources in a ring: the first eight analytic, the last eight "
        "past the cap and revealed through the world field's tier; logs FOG-TIER per shot; "
        "overrides every other reveal mode"
    );
    IREngine::args().flag(
        "--channel-probe",
        "One channel-2 source over matching/default BODY subjects and a FIELD slab; logs "
        "FOG-CHANNEL-PROBE and overrides every other reveal mode"
    );
    IREngine::args().flag(
        "--explored-decay",
        "Explored-state decay and per-cell channels over a persisted field: memory panels "
        "before and after the clock passes the duration, a far panel expired on reload, and "
        "eighth/ninth-source panels split by cell channel; logs FOG-EXPLORED-DECAY per shot and "
        "overrides every other reveal mode"
    );
    IREngine::registerLuaBindings([](IRScript::LuaScript &script) {
        script.bindLuaFog();
        script.lua()["fogSelftestEntity"] = []() {
            return static_cast<double>(g_fogDemo.luaProbe_.probeEntity_);
        };
        script.lua()["fogSelftestEntityHandle"] = []() {
            return IRScript::LuaEntity{g_fogDemo.luaProbe_.probeEntity_};
        };
        script.lua()["fogCapSelftestDone"] = []() { g_fogDemo.luaProbe_.capSelftestDone_ = true; };
        script.lua()["fogSetupSelftestDone"] = []() {
            g_fogDemo.luaProbe_.setupSelftestDone_ = true;
        };
        script.lua()["fogBenchMicros"] = []() { return losBenchMicros(); };
        script.lua()["fogLosBenchEye"] = [](sol::this_state state) {
            const vec3 eye = occlusionGroundEye();
            return sol::state_view(state).create_table_with(1, eye.x, 2, eye.y, 3, eye.z);
        };
        script.lua()["fogLosBenchTargets"] = [](sol::this_state state) {
            sol::table targets = sol::state_view(state).create_table(3 * kLosBenchTargetCount, 0);
            for (int i = 0; i < kLosBenchTargetCount; ++i) {
                const vec3 target = g_fogDemo.losBench_.targets_[static_cast<std::size_t>(i)];
                targets[3 * i + 1] = target.x;
                targets[3 * i + 2] = target.y;
                targets[3 * i + 3] = target.z;
            }
            return targets;
        };
        script.lua()["fogLosBenchReport"] = [](double perCallMicros,
                                               double capturedMicros,
                                               sol::table perCall,
                                               sol::table captured) {
            g_fogDemo.losBench_.luaPerCallMicros_ = perCallMicros;
            g_fogDemo.losBench_.luaCapturedMicros_ = capturedMicros;
            copyLosBenchLuaVerdicts(perCall, g_fogDemo.losBench_.luaPerCall_);
            copyLosBenchLuaVerdicts(captured, g_fogDemo.losBench_.luaCaptured_);
            g_fogDemo.losBench_.luaReported_ = true;
        };
    });
    IREngine::init(argc, argv);
    g_fogDemo.capture_.warmupFrames_ = IREngine::args().autoScreenshotWarmupFrames();
    g_fogDemo.misc_.lightingDensityCheck_ = IREngine::args().getFlag("--lighting-density-check");
    if (g_fogDemo.misc_.lightingDensityCheck_) {
        const auto &args = IREngine::args();
        const bool overflow = args.getFlag("--peraxis-overflow");
        const auto occlusion = args.getEnum("--occlusion");
        bool compatible =
            g_fogDemo.capture_.warmupFrames_ > 0 &&
            ((overflow && occlusion == "none") || (!overflow && occlusion == "high-ground"));
        for (const char *flag :
             {"--moving-observer",
              "--player-walk",
              "--edge-zoom",
              "--edge-sdf-blocker",
              "--detached-edge",
              "--detached-body",
              "--detached-body-hidden",
              "--detached-body-no-solid",
              "--detached-exempt",
              "--detached-field-hidden",
              "--edge-smooth",
              "--edge-yaw-sweep",
              "--edge-zcost",
              "--edge-zcost-asym",
              "--edge-zcost-ceiling",
              "--entity-reveal",
              "--entity-reveal-soft-edge",
              "--lua-fog-selftest",
              "--los-query-bench",
              "--world-pan",
              "--depth-slab",
              "--many-sources",
              "--channel-probe",
              "--explored-decay"}) {
            compatible = compatible && !args.wasProvided(flag);
        }
        compatible = compatible && args.autoProfileFrames() == 0;
        if (!compatible) {
            std::fprintf(
                stderr,
                "--lighting-density-check requires --auto-screenshot and "
                "exactly one of --peraxis-overflow or --occlusion=high-ground, "
                "without another scene mode or frame profiling\n"
            );
            return 2;
        }
        IRRender::setSubdivisionMode(IRRender::SubdivisionMode::FULL);
        IRRender::setVoxelRenderSubdivisions(8);
    }
    g_fogDemo.movingObserver_.enabled_ = IREngine::args().getFlag("--moving-observer");
    g_fogDemo.playerWalk_.enabled_ = IREngine::args().getFlag("--player-walk");
    g_fogDemo.edge_.zoom_ = IREngine::args().getFlag("--edge-zoom");
    g_fogDemo.edge_.sdfBlocker_ = IREngine::args().getFlag("--edge-sdf-blocker");
    g_fogDemo.detached_.bodyNoSolid_ = IREngine::args().getFlag("--detached-body-no-solid");
    g_fogDemo.detached_.exempt_ = IREngine::args().getFlag("--detached-exempt");
    g_fogDemo.detached_.fieldHidden_ = IREngine::args().getFlag("--detached-field-hidden");
    g_fogDemo.detached_.bodyHidden_ =
        IREngine::args().getFlag("--detached-body-hidden") || g_fogDemo.detached_.bodyNoSolid_;
    g_fogDemo.detached_.body_ =
        IREngine::args().getFlag("--detached-body") || g_fogDemo.detached_.bodyHidden_;
    g_fogDemo.detached_.edge_ = IREngine::args().getFlag("--detached-edge") ||
                                g_fogDemo.detached_.body_ || g_fogDemo.detached_.exempt_ ||
                                g_fogDemo.detached_.fieldHidden_;
    g_fogDemo.edge_.smooth_ = IREngine::args().getFlag("--edge-smooth");
    g_fogDemo.edge_.yawSweep_ = IREngine::args().getFlag("--edge-yaw-sweep");
    g_fogDemo.edge_.zCost_ = IREngine::args().getFlag("--edge-zcost");
    g_fogDemo.edge_.zCostAsym_ = IREngine::args().getFlag("--edge-zcost-asym");
    g_fogDemo.edge_.zCostCeiling_ = IREngine::args().getFlag("--edge-zcost-ceiling");
    g_fogDemo.entityReveal_.enabled_ = IREngine::args().getFlag("--entity-reveal");
    g_fogDemo.entityReveal_.softEdge_ = IREngine::args().getFlag("--entity-reveal-soft-edge");
    g_fogDemo.ghostPolicy_.enabled_ = IREngine::args().getFlag("--ghost-policy");
    g_fogDemo.entityReveal_.softEdge_ =
        g_fogDemo.entityReveal_.softEdge_ || g_fogDemo.ghostPolicy_.enabled_;
    g_fogDemo.entityReveal_.enabled_ =
        g_fogDemo.entityReveal_.enabled_ || g_fogDemo.ghostPolicy_.enabled_;
    g_fogDemo.entityReveal_.enabled_ =
        g_fogDemo.entityReveal_.enabled_ ||
        (g_fogDemo.entityReveal_.softEdge_ && !g_fogDemo.detached_.body_);
    g_fogDemo.ceiling_.phase_ = IREngine::args().getFloat("--ceiling-phase");
    g_fogDemo.ceiling_.hard_ = IREngine::args().getFlag("--ceiling-hard");
    g_fogDemo.ceiling_.shadowGrid_ = IREngine::args().getFlag("--ceiling-shadow-grid");
    g_fogDemo.ceiling_.shadowCurved_ = IREngine::args().getFlag("--ceiling-shadow-curved");
    g_fogDemo.ceiling_.shadow_ = IREngine::args().getFlag("--ceiling-shadow") ||
                                 g_fogDemo.ceiling_.shadowCurved_ || g_fogDemo.ceiling_.shadowGrid_;
    g_fogDemo.ceiling_.treatment_ =
        IREngine::args().getFlag("--ceiling-treatment") || g_fogDemo.ceiling_.shadow_;
    g_fogDemo.ceiling_.revealTreatment_ = IREngine::args().getFlag("--reveal-treatment");
    g_fogDemo.misc_.fogDebugColor_ =
        IREngine::args().getFlag("--fog-debug-color") || g_fogDemo.ceiling_.treatment_;
    g_fogDemo.misc_.perAxisOverflow_ = IREngine::args().getFlag("--peraxis-overflow");
    if (g_fogDemo.misc_.perAxisOverflow_) {
        g_fogDemo.edge_.zCostCeiling_ = true;
        g_fogDemo.misc_.fogDebugColor_ = true;
    }
    g_fogDemo.luaProbe_.selftest_ = IREngine::args().getFlag("--lua-fog-selftest");
    g_fogDemo.worldPan_.enabled_ = IREngine::args().getFlag("--world-pan");
    g_fogDemo.misc_.noSunShadows_ = IREngine::args().getFlag("--no-sun-shadows");
    g_fogDemo.depthSlab_.enabled_ =
        IREngine::args().getFlag("--depth-slab") && !g_fogDemo.worldPan_.enabled_;
    g_fogDemo.exploredDecay_.enabled_ =
        IREngine::args().getFlag("--explored-decay") && !g_fogDemo.worldPan_.enabled_ &&
        !g_fogDemo.depthSlab_.enabled_ && !g_fogDemo.luaProbe_.selftest_;
    g_fogDemo.channel_.enabled_ = IREngine::args().getFlag("--channel-probe") &&
                                  !g_fogDemo.worldPan_.enabled_ && !g_fogDemo.depthSlab_.enabled_ &&
                                  !g_fogDemo.exploredDecay_.enabled_ &&
                                  !g_fogDemo.luaProbe_.selftest_;
    g_fogDemo.manySources_.enabled_ =
        IREngine::args().getFlag("--many-sources") && !g_fogDemo.worldPan_.enabled_ &&
        !g_fogDemo.depthSlab_.enabled_ && !g_fogDemo.exploredDecay_.enabled_ &&
        !g_fogDemo.channel_.enabled_ && !g_fogDemo.luaProbe_.selftest_;
    if (g_fogDemo.channel_.enabled_ || g_fogDemo.worldPan_.enabled_ ||
        g_fogDemo.exploredDecay_.enabled_) {
        g_fogDemo.misc_.fogDebugColor_ = true;
    }
    g_fogDemo.occlusion_.scene_ =
        FogDemo::parseOcclusionScene(IREngine::args().getEnum("--occlusion"));
    g_fogDemo.losBench_.enabled_ =
        IREngine::args().getFlag("--los-query-bench") && !g_fogDemo.luaProbe_.selftest_ &&
        !g_fogDemo.worldPan_.enabled_ && !g_fogDemo.depthSlab_.enabled_ &&
        !g_fogDemo.exploredDecay_.enabled_ && !g_fogDemo.channel_.enabled_ &&
        !g_fogDemo.manySources_.enabled_;
    if (g_fogDemo.losBench_.enabled_) {
        g_fogDemo.occlusion_.scene_ = OcclusionScene::GROUND;
    }
    g_fogDemo.occlusion_.losSoftness_ = IREngine::args().getFloat("--los-softness");
    if (g_fogDemo.luaProbe_.selftest_ || g_fogDemo.worldPan_.enabled_ ||
        g_fogDemo.depthSlab_.enabled_ || g_fogDemo.exploredDecay_.enabled_ ||
        g_fogDemo.channel_.enabled_ || g_fogDemo.manySources_.enabled_) {
        g_fogDemo.occlusion_.scene_ = OcclusionScene::NONE;
    }
    if (g_fogDemo.occlusion_.scene_ == OcclusionScene::COLUMN_TOP) {
        g_fogDemo.misc_.fogDebugColor_ = true;
    }
    if (g_fogDemo.luaProbe_.selftest_ || g_fogDemo.worldPan_.enabled_ ||
        g_fogDemo.depthSlab_.enabled_ || g_fogDemo.exploredDecay_.enabled_ ||
        g_fogDemo.channel_.enabled_ || g_fogDemo.manySources_.enabled_ ||
        g_fogDemo.occlusion_.scene_ != OcclusionScene::NONE) {
        g_fogDemo.entityReveal_.enabled_ = false;
        g_fogDemo.misc_.perAxisOverflow_ = false;
        g_fogDemo.ceiling_.treatment_ = false;
        g_fogDemo.ceiling_.shadow_ = false;
        g_fogDemo.ceiling_.shadowCurved_ = false;
        g_fogDemo.ceiling_.shadowGrid_ = false;
    }
    if (g_fogDemo.ceiling_.treatment_) {
        g_fogDemo.entityReveal_.enabled_ = false;
        g_fogDemo.misc_.perAxisOverflow_ = false;
    }
    if (g_fogDemo.luaProbe_.selftest_ || g_fogDemo.worldPan_.enabled_ ||
        g_fogDemo.depthSlab_.enabled_ || g_fogDemo.exploredDecay_.enabled_ ||
        g_fogDemo.channel_.enabled_ || g_fogDemo.manySources_.enabled_ ||
        g_fogDemo.entityReveal_.enabled_ || g_fogDemo.ceiling_.treatment_ ||
        g_fogDemo.occlusion_.scene_ != OcclusionScene::NONE) {
        g_fogDemo.movingObserver_.enabled_ = false;
        g_fogDemo.playerWalk_.enabled_ = false;
        g_fogDemo.edge_.zoom_ = false;
        g_fogDemo.edge_.sdfBlocker_ = false;
        g_fogDemo.detached_.edge_ = false;
        g_fogDemo.edge_.smooth_ = false;
        g_fogDemo.edge_.yawSweep_ = false;
        g_fogDemo.edge_.zCost_ = false;
        g_fogDemo.edge_.zCostAsym_ = false;
        g_fogDemo.edge_.zCostCeiling_ = false;
    }
    // --edge-yaw-sweep owns the same scene as --edge-zoom (boundary objects +
    // origin vision circle); it only swaps the static climbing-zoom shots for a
    // yaw sweep, so turn the edge scene on.
    if (g_fogDemo.edge_.yawSweep_) {
        g_fogDemo.edge_.zoom_ = true;
    }
    // The reveal modes are mutually exclusive; precedence: --edge-zcost-asym, then
    // --edge-zcost-ceiling, then --edge-zcost, then --detached-edge, then
    // --edge-sdf-blocker, then --edge-zoom / --edge-yaw-sweep, then --edge-smooth,
    // then --player-walk, then --moving-observer (each owns its own scene + shots).
    if (g_fogDemo.edge_.zCostAsym_) {
        if (g_fogDemo.edge_.zCostCeiling_ || g_fogDemo.edge_.zCost_ || g_fogDemo.detached_.edge_ ||
            g_fogDemo.edge_.sdfBlocker_ || g_fogDemo.edge_.zoom_ || g_fogDemo.edge_.yawSweep_ ||
            g_fogDemo.edge_.smooth_ || g_fogDemo.playerWalk_.enabled_ ||
            g_fogDemo.movingObserver_.enabled_) {
            IR_LOG_INFO(
                "--edge-zcost-asym overrides --edge-zcost-ceiling / --edge-zcost / "
                "--detached-edge / --edge-sdf-blocker / --edge-zoom / --edge-yaw-sweep / "
                "--edge-smooth / --player-walk / --moving-observer"
            );
        }
        g_fogDemo.edge_.zCostCeiling_ = false;
        g_fogDemo.edge_.zCost_ = false;
        g_fogDemo.detached_.edge_ = false;
        g_fogDemo.edge_.sdfBlocker_ = false;
        g_fogDemo.edge_.zoom_ = false;
        g_fogDemo.edge_.yawSweep_ = false;
        g_fogDemo.edge_.smooth_ = false;
        g_fogDemo.playerWalk_.enabled_ = false;
        g_fogDemo.movingObserver_.enabled_ = false;
    } else if (g_fogDemo.edge_.zCostCeiling_) {
        if (g_fogDemo.edge_.zCost_ || g_fogDemo.detached_.edge_ || g_fogDemo.edge_.sdfBlocker_ ||
            g_fogDemo.edge_.zoom_ || g_fogDemo.edge_.yawSweep_ || g_fogDemo.edge_.smooth_ ||
            g_fogDemo.playerWalk_.enabled_ || g_fogDemo.movingObserver_.enabled_) {
            IR_LOG_INFO(
                "--edge-zcost-ceiling overrides --edge-zcost / --detached-edge / "
                "--edge-sdf-blocker / --edge-zoom / --edge-yaw-sweep / --edge-smooth / "
                "--player-walk / --moving-observer"
            );
        }
        g_fogDemo.edge_.zCost_ = false;
        g_fogDemo.detached_.edge_ = false;
        g_fogDemo.edge_.sdfBlocker_ = false;
        g_fogDemo.edge_.zoom_ = false;
        g_fogDemo.edge_.yawSweep_ = false;
        g_fogDemo.edge_.smooth_ = false;
        g_fogDemo.playerWalk_.enabled_ = false;
        g_fogDemo.movingObserver_.enabled_ = false;
    } else if (g_fogDemo.edge_.zCost_) {
        if (g_fogDemo.detached_.edge_ || g_fogDemo.edge_.sdfBlocker_ || g_fogDemo.edge_.zoom_ ||
            g_fogDemo.edge_.yawSweep_ || g_fogDemo.edge_.smooth_ ||
            g_fogDemo.playerWalk_.enabled_ || g_fogDemo.movingObserver_.enabled_) {
            IR_LOG_INFO(
                "--edge-zcost overrides --detached-edge / --edge-sdf-blocker / --edge-zoom / "
                "--edge-yaw-sweep / --edge-smooth / --player-walk / --moving-observer"
            );
        }
        g_fogDemo.detached_.edge_ = false;
        g_fogDemo.edge_.sdfBlocker_ = false;
        g_fogDemo.edge_.zoom_ = false;
        g_fogDemo.edge_.yawSweep_ = false;
        g_fogDemo.edge_.smooth_ = false;
        g_fogDemo.playerWalk_.enabled_ = false;
        g_fogDemo.movingObserver_.enabled_ = false;
    } else if (g_fogDemo.detached_.edge_) {
        if (g_fogDemo.edge_.sdfBlocker_ || g_fogDemo.edge_.zoom_ || g_fogDemo.edge_.yawSweep_ ||
            g_fogDemo.edge_.smooth_ || g_fogDemo.playerWalk_.enabled_ ||
            g_fogDemo.movingObserver_.enabled_) {
            IR_LOG_INFO(
                "--detached-edge overrides --edge-sdf-blocker / --edge-zoom / --edge-yaw-sweep / "
                "--edge-smooth / --player-walk / --moving-observer"
            );
        }
        g_fogDemo.edge_.sdfBlocker_ = false;
        g_fogDemo.edge_.zoom_ = false;
        g_fogDemo.edge_.yawSweep_ = false;
        g_fogDemo.edge_.smooth_ = false;
        g_fogDemo.playerWalk_.enabled_ = false;
        g_fogDemo.movingObserver_.enabled_ = false;
    } else if (g_fogDemo.edge_.sdfBlocker_) {
        if (g_fogDemo.edge_.zoom_ || g_fogDemo.edge_.yawSweep_ || g_fogDemo.edge_.smooth_ ||
            g_fogDemo.playerWalk_.enabled_ || g_fogDemo.movingObserver_.enabled_) {
            IR_LOG_INFO(
                "--edge-sdf-blocker overrides --edge-zoom / --edge-yaw-sweep / --edge-smooth / "
                "--player-walk / --moving-observer"
            );
        }
        g_fogDemo.edge_.zoom_ = false;
        g_fogDemo.edge_.yawSweep_ = false;
        g_fogDemo.edge_.smooth_ = false;
        g_fogDemo.playerWalk_.enabled_ = false;
        g_fogDemo.movingObserver_.enabled_ = false;
    } else if (g_fogDemo.edge_.zoom_) {
        if (g_fogDemo.edge_.smooth_ || g_fogDemo.playerWalk_.enabled_ ||
            g_fogDemo.movingObserver_.enabled_) {
            IR_LOG_INFO("--edge-zoom overrides --edge-smooth / --player-walk / --moving-observer");
        }
        g_fogDemo.edge_.smooth_ = false;
        g_fogDemo.playerWalk_.enabled_ = false;
        g_fogDemo.movingObserver_.enabled_ = false;
    } else if (g_fogDemo.edge_.smooth_) {
        if (g_fogDemo.playerWalk_.enabled_ || g_fogDemo.movingObserver_.enabled_) {
            IR_LOG_INFO("--edge-smooth overrides --player-walk / --moving-observer");
        }
        g_fogDemo.playerWalk_.enabled_ = false;
        g_fogDemo.movingObserver_.enabled_ = false;
    } else if (g_fogDemo.playerWalk_.enabled_ && g_fogDemo.movingObserver_.enabled_) {
        IR_LOG_INFO(
            "--player-walk and --moving-observer are mutually exclusive; ignoring --moving-observer"
        );
        g_fogDemo.movingObserver_.enabled_ = false;
    }

    IR_LOG_INFO("Starting creation: fog_demo");
    if (IREngine::args().autoProfileFrames() > 0) {
        IRRender::gpuStageTiming().enabled_ = true;
    }
    initSystems();
    // These modes assert on FOG_TO_TRIXEL's canvas writes, which a surface
    // route leaves to the composite, so they keep fog in compute. The curved
    // ceiling-shadow fixture compares shadow reach under the fog rim, which
    // only the sampled sun-shadow factors hold.
    if (g_fogDemo.channel_.enabled_ || g_fogDemo.worldPan_.enabled_ ||
        g_fogDemo.exploredDecay_.enabled_ || g_fogDemo.ghostPolicy_.enabled_ ||
        g_fogDemo.ceiling_.shadowCurved_) {
        IRPrefab::PerAxisSurfaceLighting::setEnabled(false);
    }
    if (g_fogDemo.misc_.noSunShadows_) {
        IRRender::setSunShadowsEnabled(false);
    }
    // The explored-decay fixture's hidden box reaches the overflow lane only
    // as faces the rotated view cannot see, and its probe requires the lane's
    // fog pass to have entries to paint, so this mode keeps every cardinal
    // loser.
    if (g_fogDemo.exploredDecay_.enabled_) {
        IRPrefab::PerAxisCanvas::setOverflowRejectionEnabled(false);
    }
    initCommands();
    initEntities();
    IREngine::gameLoop();
    return 0;
}

void initSystems() {
    std::list<IRSystem::SystemId> updatePipeline = IRPrefab::Pipeline::voxelUpdate();
    const std::list<IRSystem::SystemId> revealPipeline = IRPrefab::Fog::revealSystems();
    for (IRSystem::SystemId system : revealPipeline) {
        IRSystem::insertBefore(updatePipeline, IRSystem::UPDATE_VOXEL_SET_CHILDREN, system);
    }
    // --detached-edge adds the world-placed DETACHED_REVOXELIZE path:
    // PROPAGATE_CANVAS_ROTATION publishes worldPlaced_ + worldCellOffset_ onto the
    // canvas (so STAGE_1/2 recover each detached voxel's world column), and
    // REBUILD_DETACHED_VOXELS fills the private pool. Must run AFTER
    // UPDATE_VOXEL_SET_CHILDREN. Added only for that scene so the other reveal
    // modes keep their committed render-verify refs byte-identical.
    if (g_fogDemo.detached_.edge_ || g_fogDemo.ghostPolicy_.enabled_) {
        updatePipeline.push_back(IRSystem::createSystem<IRSystem::PROPAGATE_CANVAS_ROTATION>());
        updatePipeline.push_back(IRSystem::createSystem<IRSystem::REBUILD_DETACHED_VOXELS>());
    }
    IRSystem::registerPipeline(IRTime::Events::UPDATE, updatePipeline);

    // The lighting passes feed the trixel textures that FOG_TO_TRIXEL then
    // masks. FOG_TO_TRIXEL must sit immediately AFTER LIGHTING_TO_TRIXEL and
    // BEFORE TRIXEL_TO_FRAMEBUFFER — that order is the load-bearing part of the
    // fog wiring.
    std::list<IRSystem::SystemId> renderPipeline = IRPrefab::Camera::standardControlSystems();
    if (g_fogDemo.ghostPolicy_.enabled_) {
        renderPipeline.push_front(
            IRSystem::createSystem<C_GhostPolicyElbow, C_LocalTransform>(
                "FogGhostPolicyElbow",
                [](C_GhostPolicyElbow &, C_LocalTransform &transform) {
                    if (g_fogDemo.ghostPolicy_.frame_ <= 20 ||
                        g_fogDemo.ghostPolicy_.frame_ > 180) {
                        return;
                    }
                    const float angle =
                        0.45f *
                        IRMath::sin(static_cast<float>(g_fogDemo.ghostPolicy_.frame_) * 0.08f);
                    transform.rotation_ = IRMath::quatAxisAngle(vec3(0.0f, 1.0f, 0.0f), angle);
                }
            )
        );
        renderPipeline.push_front(
            IRSystem::createSystem<C_GhostPolicyMover, C_LocalTransform>(
                "FogGhostPolicyMove",
                [](C_GhostPolicyMover &, C_LocalTransform &transform) {
                    if (g_fogDemo.ghostPolicy_.frame_ > 20 &&
                        g_fogDemo.ghostPolicy_.frame_ <= 180) {
                        transform.translation_.x += 0.25f;
                    }
                }
            )
        );
        renderPipeline.push_front(IRSystem::createFrameSystem("FogGhostPolicyClock", []() {
            ++g_fogDemo.ghostPolicy_.frame_;
            if (g_fogDemo.ghostPolicy_.frame_ == 21) {
                IRPrefab::Fog::setVisionCircle(
                    kGhostPolicyHiddenObserverX,
                    0.0f,
                    14.0f,
                    kFogVisionEdgeDefault,
                    kEdgeZCostObserverZ,
                    0.0f,
                    0.0f,
                    0.0f
                );
            }
        }));
    }
    renderPipeline.push_back(IRSystem::createSystem<IRSystem::RENDERING_VELOCITY_2D_ISO>());
    std::vector<IRPrefab::Pipeline::Stage> worldStages = {
        IRPrefab::Pipeline::stage<IRSystem::FOG_LOS_BUILD>(),
        IRPrefab::Pipeline::stage<IRSystem::SHAPES_TO_TRIXEL>(),
        IRPrefab::Pipeline::stage<IRSystem::FOG_TO_TRIXEL>(),
    };
    if (g_fogDemo.ghostPolicy_.enabled_) {
        worldStages.push_back(IRPrefab::Pipeline::stage<IRSystem::UPDATE_JOINT_MATRICES>());
        worldStages.push_back(IRPrefab::Pipeline::stage<IRSystem::UPDATE_VOXEL_POSITIONS_GPU>());
    }
    std::list<IRSystem::SystemId> worldPipeline = IRPrefab::Pipeline::worldRender(worldStages);
    // The body and surface probes' "before" snapshot reads the lit composite
    // the fog pass is about to modulate, so it sits between the two.
    const bool occlusionSurfaceProbe = g_fogDemo.occlusion_.scene_ == OcclusionScene::HIGH_GROUND &&
                                       g_fogDemo.occlusion_.losSoftness_ > kFogLosHardGate &&
                                       g_fogDemo.ceiling_.revealTreatment_;
    const bool columnTopProbe = g_fogDemo.occlusion_.scene_ == OcclusionScene::COLUMN_TOP;
    if ((g_fogDemo.entityReveal_.enabled_ || g_fogDemo.ceiling_.treatment_ ||
         occlusionSurfaceProbe || columnTopProbe) &&
        g_fogDemo.capture_.warmupFrames_ > 1) {
        IRSystem::insertBefore(
            worldPipeline,
            IRSystem::FOG_TO_TRIXEL,
            IRSystem::createFrameSystem("FogBodyProbeBeforeSnapshot", [occlusionSurfaceProbe]() {
                FogDemo::snapshotBodyProbeBeforeFog(g_fogDemo);
                if (occlusionSurfaceProbe) {
                    FogDemo::snapshotOcclusionHoleBefore(g_fogDemo);
                }
            })
        );
    }
    renderPipeline.splice(renderPipeline.end(), worldPipeline);
    if (g_fogDemo.luaProbe_.selftest_) {
        renderPipeline.push_back(IRSystem::createFrameSystem("FogLuaBindingProbe", []() {
            probeLuaFogUpload(g_fogDemo);
        }));
    }
    IRPrefab::Pipeline::StageOptions presentOptions{};
    // --detached-edge composites the world-placed detached canvas (with its
    // cross-sectioned voxels from STAGE_1/2) onto the main framebuffer between
    // TRIXEL_TO_FRAMEBUFFER and FRAMEBUFFER_TO_SCREEN. Added only for that
    // scene so the other reveal modes keep their committed refs byte-identical.
    if (g_fogDemo.detached_.edge_ || g_fogDemo.ghostPolicy_.enabled_) {
        presentOptions.with_.push_back(
            IRPrefab::Pipeline::stage<IRSystem::ENTITY_CANVAS_TO_FRAMEBUFFER>()
        );
    }
    renderPipeline.splice(renderPipeline.end(), IRPrefab::Pipeline::present(presentOptions));

    // --moving-observer: a once-per-frame beginTick hook (same idiom as the
    // day_cycle sun hook) that re-points the analytic vision circle at the
    // advancing float center. Pushed to the front so the new fog is current
    // before VOXEL_TO_TRIXEL / FOG_TO_TRIXEL run this frame.
    if (g_fogDemo.movingObserver_.enabled_) {
        IRSystem::SystemId observerTickId =
            IRSystem::createFrameSystem("FogMovingObserverTick", []() {
                driveMovingObserver(g_fogDemo);
            });
        renderPipeline.push_front(observerTickId);
    }

    // --player-walk: same render-front placement as --moving-observer. The walk
    // MUST advance per render frame, not per UPDATE tick: the UPDATE pipeline
    // runs on a wall-clock fixed timestep, so a walk hook there races ahead of
    // the auto-screenshot's render-frame warmup/settle/capture counting and the
    // captured disc overshoots its framing. Driven here, one walk step lands per
    // render frame, in lockstep with the capture counter. The marker entity's
    // C_WorldTransform is refreshed by UPDATE's PROPAGATE_TRANSFORM at most one
    // frame later — invisible at the sub-voxel per-frame step.
    if (g_fogDemo.playerWalk_.enabled_) {
        IRSystem::SystemId walkTickId =
            IRSystem::createFrameSystem("FogPlayerWalkTick", []() { drivePlayerWalk(g_fogDemo); });
        renderPipeline.push_front(walkTickId);
    }

    if (g_fogDemo.occlusion_.scene_ != OcclusionScene::NONE &&
        g_fogDemo.capture_.warmupFrames_ > 0) {
        renderPipeline.push_front(IRSystem::createFrameSystem("FogOcclusionLineOfSightProbe", []() {
            FogDemo::probeOcclusionLineOfSight(g_fogDemo);
        }));
    }

    if (g_fogDemo.losBench_.enabled_) {
        renderPipeline.push_front(IRSystem::createFrameSystem("FogLosQueryBench", []() {
            runLosQueryBench(g_fogDemo);
        }));
    }

    if (g_fogDemo.entityReveal_.enabled_ && !g_fogDemo.ghostPolicy_.enabled_ &&
        g_fogDemo.capture_.warmupFrames_ > 0) {
        IRSystem::SystemId probeTickId =
            IRSystem::createFrameSystem("FogEntityRevealIdProbe", []() {
                FogDemo::probeEntityRevealIds(g_fogDemo);
            });
        renderPipeline.push_front(probeTickId);
        IRSystem::SystemId bodyProbeTickId = IRSystem::createFrameSystem("FogBodyProbe", []() {
            FogDemo::probeEntityRevealBodies(g_fogDemo);
        });
        renderPipeline.push_front(bodyProbeTickId);
    }

    if (g_fogDemo.ceiling_.treatment_ && !g_fogDemo.ceiling_.shadow_ &&
        g_fogDemo.capture_.warmupFrames_ > 4) {
        renderPipeline.push_front(IRSystem::createFrameSystem("FogCeilingSurfaceProbe", []() {
            probeCeilingSurface(g_fogDemo);
        }));
    }
    if (g_fogDemo.ceiling_.shadow_ && g_fogDemo.capture_.warmupFrames_ > 0) {
        renderPipeline.push_front(IRSystem::createFrameSystem("FogCeilingShadowProbe", []() {
            probeCeilingShadow(g_fogDemo);
        }));
    }
    if (occlusionSurfaceProbe && g_fogDemo.capture_.warmupFrames_ > 1) {
        renderPipeline.push_front(IRSystem::createFrameSystem("FogOcclusionSurfaceProbe", []() {
            FogDemo::probeOcclusionSurface(g_fogDemo);
            FogDemo::driveOcclusionHoleControl(g_fogDemo);
        }));
    }
    if (columnTopProbe && g_fogDemo.capture_.warmupFrames_ > 1) {
        renderPipeline.push_front(IRSystem::createFrameSystem("FogColumnTopProbe", []() {
            FogDemo::probeColumnTop(g_fogDemo);
        }));
    }

    if (g_fogDemo.edge_.zCostCeiling_ && g_fogDemo.misc_.fogDebugColor_ &&
        g_fogDemo.capture_.warmupFrames_ > 0) {
        IRSystem::SystemId probeTickId = IRSystem::createFrameSystem("FogPaintProbe", []() {
            probeCeilingPillarPaint(g_fogDemo);
        });
        renderPipeline.push_front(probeTickId);
        IRSystem::SystemId perAxisProbeTickId =
            IRSystem::createFrameSystem("FogPerAxisPaintProbe", []() {
                probePerAxisPaint(g_fogDemo);
            });
        renderPipeline.push_front(perAxisProbeTickId);
    }

    if (g_fogDemo.depthSlab_.enabled_) {
        renderPipeline.push_front(IRSystem::createFrameSystem("FogDepthSlabTick", []() {
            driveDepthSlab(g_fogDemo);
        }));
    }

    // --explored-decay advances the fog's simulation clock at the render
    // front, a serial phase ahead of the frame's gather and fog readers.
    if (g_fogDemo.exploredDecay_.enabled_) {
        renderPipeline.push_front(IRSystem::createFrameSystem("FogExploredDecayClock", []() {
            FogDemo::driveExploredDecayClock(g_fogDemo);
        }));
    }

    if (g_fogDemo.capture_.warmupFrames_ > 0) {
        IRVideo::AutoScreenshotConfig cfg{};
        cfg.warmupFrames_ = g_fogDemo.capture_.warmupFrames_;
        cfg.settleFrames_ = g_fogDemo.ceiling_.treatment_ && !g_fogDemo.ceiling_.shadow_ ? 8 : 3;
        g_fogDemo.capture_.settleFrames_ = cfg.settleFrames_;
        if (g_fogDemo.misc_.lightingDensityCheck_) {
            cfg.onCaptureFrame_ = &probeLightingDensity;
        } else if (g_fogDemo.worldPan_.enabled_) {
            cfg.onCaptureFrame_ = &probeWorldPan;
        } else if (g_fogDemo.ghostPolicy_.enabled_) {
            cfg.onCaptureFrame_ = &probeGhostPolicy;
        } else if (g_fogDemo.depthSlab_.enabled_) {
            cfg.onCaptureFrame_ = &probeDepthSlab;
        } else if (g_fogDemo.exploredDecay_.enabled_) {
            cfg.onCaptureFrame_ = &probeExploredDecay;
        } else if (g_fogDemo.channel_.enabled_) {
            cfg.onCaptureFrame_ = &probeChannel;
        } else if (g_fogDemo.manySources_.enabled_) {
            cfg.onCaptureFrame_ = &probeManySources;
        } else if (
            g_fogDemo.detached_.body_ || g_fogDemo.detached_.exempt_ ||
            g_fogDemo.detached_.fieldHidden_
        ) {
            cfg.onCaptureFrame_ = &probeDetachedCanvas;
        } else if (occlusionSurfaceProbe) {
            cfg.onCaptureFrame_ = &probeOcclusionHoles;
        }
        // --edge-zcost-asym / --edge-zcost-ceiling capture the asymmetric /
        // hard-ceiling height-penalty readouts; --detached-edge zooms on a
        // detached-canvas cross-section; --edge-yaw-sweep sweeps the GRID
        // cross-section through the per-axis rotation route; --edge-zoom /
        // --edge-smooth zoom on the GRID cross-section clip edge (hard vs smooth
        // disc); --player-walk captures the walking reveal sequence; the
        // default captures the three static fog-boundary shots.
        if (g_fogDemo.ghostPolicy_.enabled_) {
            IRVideo::setAutoScreenshotShots(cfg, kGhostPolicyShots);
        } else if (g_fogDemo.misc_.lightingDensityCheck_) {
            IRVideo::setAutoScreenshotShots(cfg, kLightingDensityShots);
        } else if (g_fogDemo.worldPan_.enabled_) {
            IRVideo::setAutoScreenshotShots(cfg, kWorldPanShots);
        } else if (g_fogDemo.depthSlab_.enabled_) {
            IRVideo::setAutoScreenshotShots(cfg, kDepthSlabShots);
        } else if (g_fogDemo.exploredDecay_.enabled_) {
            IRVideo::setAutoScreenshotShots(cfg, kExploredDecayShots);
        } else if (g_fogDemo.channel_.enabled_) {
            IRVideo::setAutoScreenshotShots(cfg, kChannelProbeShots);
        } else if (g_fogDemo.manySources_.enabled_) {
            IRVideo::setAutoScreenshotShots(cfg, kManySourcesShots);
        } else if (g_fogDemo.occlusion_.scene_ != OcclusionScene::NONE) {
            switch (g_fogDemo.occlusion_.scene_) {
            case OcclusionScene::GROUND:
                IRVideo::setAutoScreenshotShots(cfg, kOcclusionGroundShots);
                break;
            case OcclusionScene::HIGH_GROUND:
                if (occlusionSurfaceProbe) {
                    IRVideo::setAutoScreenshotShots(cfg, kOcclusionHighGroundSoftTreatedShots);
                } else if (g_fogDemo.occlusion_.losSoftness_ > kFogLosHardGate) {
                    IRVideo::setAutoScreenshotShots(cfg, kOcclusionHighGroundSoftShots);
                } else {
                    IRVideo::setAutoScreenshotShots(cfg, kOcclusionHighGroundShots);
                }
                break;
            case OcclusionScene::BLOCKER:
                IRVideo::setAutoScreenshotShots(cfg, kOcclusionBlockerShots);
                break;
            case OcclusionScene::BLOCKER_INERT:
                IRVideo::setAutoScreenshotShots(cfg, kOcclusionBlockerInertShots);
                break;
            case OcclusionScene::TWO_SOURCES:
                IRVideo::setAutoScreenshotShots(cfg, kOcclusionTwoSourcesShots);
                break;
            case OcclusionScene::FLAT:
                IRVideo::setAutoScreenshotShots(cfg, kOcclusionFlatShots);
                break;
            case OcclusionScene::GROUND_LOS_OFF:
                IRVideo::setAutoScreenshotShots(cfg, kOcclusionGroundLosOffShots);
                break;
            case OcclusionScene::COLUMN_TOP:
                IRVideo::setAutoScreenshotShots(cfg, kOcclusionColumnTopShots);
                break;
            case OcclusionScene::NONE:
                break;
            }
        } else if (g_fogDemo.ceiling_.shadowCurved_) {
            IRVideo::setAutoScreenshotShots(cfg, kCeilingShadowCurvedShots);
        } else if (g_fogDemo.ceiling_.shadow_) {
            IRVideo::setAutoScreenshotShots(cfg, kCeilingShadowShots);
        } else if (g_fogDemo.ceiling_.treatment_ && g_fogDemo.ceiling_.hard_) {
            IRVideo::setAutoScreenshotShots(cfg, kCeilingHardShots);
        } else if (g_fogDemo.ceiling_.treatment_ && g_fogDemo.ceiling_.revealTreatment_) {
            IRVideo::setAutoScreenshotShots(cfg, kCeilingTreatmentShots);
        } else if (g_fogDemo.ceiling_.treatment_) {
            IRVideo::setAutoScreenshotShots(cfg, kCeilingShots);
        } else if (g_fogDemo.misc_.perAxisOverflow_) {
            IRVideo::setAutoScreenshotShots(cfg, kPerAxisOverflowShots);
        } else if (g_fogDemo.entityReveal_.softEdge_ && !g_fogDemo.detached_.body_) {
            IRVideo::setAutoScreenshotShots(cfg, kEntityRevealSoftShots);
        } else if (g_fogDemo.entityReveal_.enabled_) {
            IRVideo::setAutoScreenshotShots(cfg, kEntityRevealShots);
        } else if (g_fogDemo.edge_.zCostAsym_) {
            IRVideo::setAutoScreenshotShots(cfg, kEdgeZCostAsymShots);
        } else if (g_fogDemo.edge_.zCostCeiling_ && g_fogDemo.misc_.fogDebugColor_) {
            IRVideo::setAutoScreenshotShots(cfg, kEdgeZCostCeilingPaintShots);
        } else if (g_fogDemo.edge_.zCostCeiling_) {
            IRVideo::setAutoScreenshotShots(cfg, kEdgeZCostCeilingShots);
        } else if (g_fogDemo.edge_.zCost_) {
            IRVideo::setAutoScreenshotShots(cfg, kEdgeZCostShots);
        } else if (g_fogDemo.detached_.exempt_) {
            IRVideo::setAutoScreenshotShots(cfg, kDetachedExemptShots);
        } else if (g_fogDemo.detached_.fieldHidden_) {
            IRVideo::setAutoScreenshotShots(cfg, kDetachedFieldHiddenShots);
        } else if (g_fogDemo.detached_.bodyNoSolid_) {
            IRVideo::setAutoScreenshotShots(cfg, kDetachedBodyNoSolidShots);
        } else if (g_fogDemo.detached_.bodyHidden_) {
            IRVideo::setAutoScreenshotShots(cfg, kDetachedBodyHiddenShots);
        } else if (g_fogDemo.detached_.body_ && g_fogDemo.entityReveal_.softEdge_) {
            IRVideo::setAutoScreenshotShots(cfg, kDetachedBodySoftShots);
        } else if (g_fogDemo.detached_.body_) {
            IRVideo::setAutoScreenshotShots(cfg, kDetachedBodyShots);
        } else if (g_fogDemo.detached_.edge_) {
            IRVideo::setAutoScreenshotShots(cfg, kDetachedEdgeShots);
        } else if (g_fogDemo.edge_.yawSweep_) {
            // Fixed zoom + origin, step yaw across [0.05, 0.70] rad — one cardinal
            // quadrant (< π/4), constant visible-face triplet — so the cut-face
            // cross-section is exercised purely through the per-axis rotation route.
            // Mirror of shape_debug's --yaw-sweep shot construction.
            constexpr float kEdgeSweepZoom = 9.0f;
            constexpr int kEdgeSweepShots = 24;
            constexpr float kYawLo = 0.05f;
            constexpr float kYawHi = 0.70f;
            g_fogDemo.edge_.yawSweepShotLabels_.reserve(kEdgeSweepShots);
            g_fogDemo.edge_.yawSweepShots_.reserve(kEdgeSweepShots);
            for (int i = 0; i < kEdgeSweepShots; ++i) {
                const float t = static_cast<float>(i) / static_cast<float>(kEdgeSweepShots - 1);
                auto &label = g_fogDemo.edge_.yawSweepShotLabels_.emplace_back();
                std::snprintf(
                    label.data(),
                    label.size(),
                    "fog_edge_yaw_%03d_of_%03d",
                    i,
                    kEdgeSweepShots
                );
                IRVideo::AutoScreenshotShot shot{};
                shot.zoom_ = kEdgeSweepZoom;
                shot.cameraIso_ = vec2(0.0f, 0.0f);
                shot.yawRadians_ = kYawLo + (kYawHi - kYawLo) * t;
                shot.label_ = label.data();
                g_fogDemo.edge_.yawSweepShots_.push_back(shot);
            }
            cfg.shots_ = g_fogDemo.edge_.yawSweepShots_.data();
            cfg.numShots_ = static_cast<int>(g_fogDemo.edge_.yawSweepShots_.size());
            IR_LOG_INFO(
                "Edge yaw-sweep: {} shots, yaw {}->{} rad at origin zoom={}",
                cfg.numShots_,
                kYawLo,
                kYawHi,
                kEdgeSweepZoom
            );
        } else if (g_fogDemo.edge_.sdfBlocker_) {
            IRVideo::setAutoScreenshotShots(cfg, kEdgeSdfBlockerShots);
        } else if (g_fogDemo.edge_.zoom_) {
            IRVideo::setAutoScreenshotShots(cfg, kEdgeShots);
        } else if (g_fogDemo.edge_.smooth_) {
            IRVideo::setAutoScreenshotShots(cfg, kEdgeSmoothShots);
        } else if (g_fogDemo.playerWalk_.enabled_) {
            IRVideo::setAutoScreenshotShots(cfg, kWalkShots);
        } else {
            IRVideo::setAutoScreenshotShots(cfg, kShots);
        }
        renderPipeline.push_back(IRVideo::createAutoScreenshotSystem(cfg));
    }

    IRSystem::registerPipeline(IRTime::Events::RENDER, renderPipeline);
}

void initCommands() {
    IRPrefab::Camera::registerStandardKeyboardCommands();
    IRCommand::registerCaptureCommands();
}

void initEntities() {
    FogDemo::initSceneEntities(g_fogDemo);
}
