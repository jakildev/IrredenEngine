#include "canvas_stress_args.hpp"

#include <algorithm>
#include <cstdio>
#include <iterator>
#include <irreden/ir_engine.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/ir_script.hpp>
#include <irreden/render/depth_probe.hpp>

namespace CanvasStress {

using namespace IRMath;

bool groupRequested(const CanvasStressState &state, std::uint32_t group) {
    return (state.settings_.onlyGroups_ & group) != 0u;
}

namespace {

constexpr float kSunAmbient = 0.30f;

struct GroupName {
    const char *name_;
    std::uint32_t bit_;
};

constexpr GroupName kGroupNames[]{
    {"maingrid", kGroupMainGrid},
    {"gridspin", kGroupGridSpin},
    {"canary", kGroupCanary},
    {"revox", kGroupReVox},
    {"orbit", kGroupOrbit},
    {"floor", kGroupFloor},
    {"compare", kGroupCompare},
    {"interpenetrate", kGroupInterpenetrate},
    {"smallzoom", kGroupSmallZoom},
    {"orbitswap", kGroupOrbitSwap},
    {"shadowreceiver", kGroupShadowReceiver},
    {"shadowcaster", kGroupShadowCaster},
    {"shadowbox", kGroupShadowBox},
    {"shadowattached", kGroupShadowAttached},
    {"shadowocclusion", kGroupShadowOcclusion},
    {"rigid", kGroupRigid},
    {"modeswitch", kGroupModeSwitch},
    {"impulse", kGroupImpulse},
    {"sharedparts", kGroupSharedParts},
    {"detach", kGroupDetach},
    {"residency", kGroupResidency},
};

std::string validGroupNames() {
    std::string names;
    for (const auto &group : kGroupNames) {
        if (!names.empty()) {
            names += ", ";
        }
        names += group.name_;
    }
    return names;
}

} // namespace

std::optional<std::uint32_t> parseSpawnGroups(const std::string &list) {
    std::uint32_t bits = 0u;
    std::size_t start = 0;
    while (start <= list.size()) {
        std::size_t end = list.find(',', start);
        if (end == std::string::npos) {
            end = list.size();
        }
        const std::string token = list.substr(start, end - start);
        if (!token.empty()) {
            const auto found = std::find_if(
                std::begin(kGroupNames),
                std::end(kGroupNames),
                [&token](const GroupName &group) { return token == group.name_; }
            );
            if (found == std::end(kGroupNames)) {
                IR_LOG_ERROR(
                    "canvas_stress: unknown --only group '{}'; valid groups: {}",
                    token,
                    validGroupNames()
                );
                return std::nullopt;
            }
            bits |= found->bit_;
        }
        start = end + 1;
    }
    return bits;
}

void readConfig(CanvasStressState &state) {
    IRScript::LuaScript configScript{IREngine::resolveScriptPath("config.lua").c_str()};
    sol::table table = configScript.getTable("canvas_stress");
    if (!table.valid()) {
        return;
    }
    sol::object gridSize = table["main_grid_size"];
    if (gridSize.is<int>())
        state.settings_.mainGridSize_ = gridSize.as<int>();
    sol::object detachedCount = table["detached_count"];
    if (detachedCount.is<int>())
        state.settings_.detachedCount_ = detachedCount.as<int>();
    sol::object zoom = table["initial_zoom"];
    if (zoom.is<float>() && !state.settings_.initialZoomSetByCli_)
        state.settings_.initialZoom_ = zoom.as<float>();
    sol::object autoRotate = table["auto_rotate"];
    if (autoRotate.is<bool>() && !state.settings_.autoRotateSetByCli_)
        state.settings_.autoRotate_ = autoRotate.as<bool>();
}

// Parse "--depth-probe-assert X,Y" (depth-write guard, tier -1) or
// "X,Y,tier=N" (per-trixel-priority tier guard, tier >= 0). The 3-field form is
// tried first; a bad value leaves the assert off so the run stays byte-identical.
void applyDepthProbeAssert(CanvasStressState &state, const std::string &value) {
    int px = 0;
    int py = 0;
    int tier = -1;
    if (std::sscanf(value.c_str(), "%d,%d,tier=%d", &px, &py, &tier) == 3) {
        state.settings_.depthProbeAssertSet_ = true;
        state.settings_.depthProbeAssertPixel_ = ivec2(px, py);
        state.settings_.depthProbeAssertTier_ = tier;
    } else if (std::sscanf(value.c_str(), "%d,%d", &px, &py) == 2) {
        state.settings_.depthProbeAssertSet_ = true;
        state.settings_.depthProbeAssertPixel_ = ivec2(px, py);
        state.settings_.depthProbeAssertTier_ = -1;
    } else {
        IR_LOG_WARN(
            "--depth-probe-assert: expected X,Y or X,Y,tier=N (e.g. 321,511 or "
            "321,511,tier=2); ignoring '{}'",
            value
        );
    }
}

// Registered defaults mirror the settings defaults for flagless runs.
void registerArgs(CanvasStressState &state) {
    IRArgs::Parser &args = IREngine::args();
    args.enumValue(
        "--gui-session",
        "Scripted GUI verification session",
        {"none", "hover_canary"},
        "none"
    );
    args.integer("--focus-canary", "Isolate a canary by its original index and center it", -1);
    args.integer(
        "--focus-revox",
        "Isolate a re-voxelize solid by its original index (0 L-prism, 1 cube, 2 grounded cube, "
        "3 mixed-parity 12x12x11 box) and center it, or place it at --focus-offset",
        -1
    );
    args.numbers(
        "--focus-offset",
        "World translation <x> <y> <z> of the focused re-voxelize solid (default the origin)",
        3
    );
    args.numbers(
        "--parity-extent",
        "Cell extent <x> <y> <z> of the mixed-parity box (--focus-revox 3; default 12 12 11)",
        3
    );
    args.integer(
        "--focus-rigid",
        "Center one rigid probe (0 solid cube, 1 frame, 2 single voxel)",
        -1
    );
    args.integer("--focus-orbit", "Isolate an orbit shape by its original index and center it", -1);
    args.flag("--focus-single-voxel", "Use one voxel in the focused orbit canvas");
    args.flag(
        "--focus-adjacent-voxels",
        "Use two coplanar neighboring voxels in the focused canvas"
    );
    args.flag(
        "--focus-coincident-voxel",
        "Add a differently colored coincident voxel to test depth ties"
    );
    args.flag(
        "--focus-mixed-shape",
        "Add two texture-rendered SDF box markers to the focused voxel canvas"
    );
    args.numbers(
        "--mixed-shape-at",
        "World position <x> <y> <z> of the first --focus-mixed-shape marker (default 3 0 0); "
        "the second sits size + 2 units along +x",
        3
    );
    args.integer("--mixed-shape-size", "Box marker voxel count per axis (minimum 1)", 1);
    args.flag("--mixed-shape-hollow", "Carve only the box marker SDF shell");
    args.flag("--mixed-shape-depth-color", "Color marker cells by surface depth");
    args.flag("--focus-identity", "Use identity rotation for the focused orbit shape");
    args.flag(
        "--focus-exact-fit-plate",
        "Allocate the focused GRID orbit shape as an exact-fit extent x 1 x extent plate"
    );
    args.string(
        "--grid-capacity-probe",
        "Append the focused GRID set's destination capacity and the main pool's slot counts "
        "to this file whenever they change",
        ""
    );
    args.flag("--focus-alternate-parity", "Shift the focused orbit canvas origin by one trixel");
    args.integer(
        "--focus-canvas-scale",
        "Scale the focused private canvas for density probes (1-4)",
        1
    );
    args.flag(
        "--pivot-origin",
        "Fix camera rotation pivot at the world origin; interactive orbit switches to camera center"
    );
    args.number("--yaw", "Initial camera yaw, radians", state.settings_.cameraYaw_);
    args.flag("--spatial-view", "Use full orthographic engine view rotation");
    args.number(
        "--elevation",
        "Spatial view elevation in radians",
        state.settings_.cameraElevation_
    );
    args.number("--roll", "Spatial view roll in radians", 0.0f);
    args.integer(
        "--subdivisions",
        "Force base voxel-render subdivision factor (#2043 repro; needs > 1)",
        state.settings_.subdivisions_
    );
    args.number("--zoom", "Override the interactive initial zoom", state.settings_.initialZoom_);
    args.flag("--auto-rotate", "Force camera auto-yaw on (overrides config.lua)");
    args.flag("--no-auto-rotate", "Force camera auto-yaw off (overrides config.lua)");
    args.flag(
        "--full-rotate",
        "Drive the camera with the full SO(3) X/Y/Z spin path, not Z-yaw only"
    );
    args.flag("--no-spin", "Freeze per-entity self-spin at quaternion identity");
    args.number(
        "--frozen-pose",
        "Freeze GRID spin cubes, detached shadowbox and rigid probes at this angle (radians) about "
        "their own axes, "
        "zero self-spin — isolates camera direction for the gap sweep",
        state.settings_.frozenPoseRad_
    );
    args.flag("--no-lighting", "Disable world lighting");
    args.flag("--no-shadows", "Disable sun shadows while retaining directional shading");
    args.flag("--no-ao", "Disable ambient occlusion");
    args.number(
        "--fog-reveal",
        "Fog the main canvas outside an analytic disc of this world radius about the origin "
        "(0 = no fog pass)",
        0.0f
    );
    args.flag("--probe-sky", "Isolate HDR sky lighting with a white sky and zero sun intensity");
    args.number("--sun-ambient", "Sun ambient floor, 0..1", kSunAmbient);
    args.numbers(
        "--probe-local-light",
        "Add an orange POINT light (no blue component) at world <x> <y> <z>",
        3
    );
    args.number("--probe-local-light-intensity", "Intensity of --probe-local-light", 1.0f);
    args.numbers(
        "--sun-direction",
        "World-to-sun vector <x> <y> <z>; nonzero, z <= 0 (+Z is down)",
        3
    );
    args.flag(
        "--voxel-face-shadows",
        "Compatibility flag: revoxelized canvases already cast from their resampled cells"
    );
    args.flag(
        "--source-face-shadows",
        "Compatibility flag: the authored-cell caster is retired; accepted and ignored"
    );
    args.flag("--legacy-depth-shadows", "Debug legacy point-depth shadow casting");
    args.integer("--probe-analytic-canvases", "Shadow-only analytic canvas mask: 1, 2 or 3", 0);
    args.flag("--probe-no-voxel-pass", "Debug shape-only shadow initialization");
    args.flag("--debug-raw-trixels", "Debug detached voxel storage as raw rectangular trixels");
    args.flag(
        "--local-trixel-display",
        "Compatibility flag: local triangle reconstruction is already the default"
    );
    args.flag("--probe-upright", "Use unrotated revoxelization and attached shadow probes");
    args.integer("--probe-canvas-size", "Shadowocclusion private canvas edge, 256 to 2048", 256);
    args.integer(
        "--probe-box-canvas-size",
        "Shadowbox private canvas edge, 128 to 1024; allows higher raster density",
        128
    );
    args.flag("--probe-staircase", "Use a stair-stepped plate and nearby overhead blocker");
    args.enumValue(
        "--probe-floor-mode",
        "Floor receiver representation (sdf|grid|revoxelized|source)",
        {"sdf", "grid", "revoxelized", "source"},
        "sdf"
    );
    args.integer(
        "--probe-floor-span",
        "Comparison floor width, clamped to 8..120 (0 uses mode default)",
        0
    );
    args.flag(
        "--probe-source-box",
        "Use continuous source faces for shadowbox (GRID/analytic selectors take precedence)"
    );
    args.flag("--probe-overlapping-source", "Add a rigid source caster on the shadowbox sun ray");
    args.integer(
        "--probe-overlapping-source-count",
        "Coincident source casters for tile pressure, 1..256",
        1
    );
    args.flag("--probe-hidden-box", "Hide the shadowbox and its cast shadow");
    args.flag(
        "--probe-particle-raster",
        "Register the stateless particle pass with one static emitter beside the floor, "
        "selecting the raster-only sun bake"
    );
    args.numbers(
        "--probe-ray-casters",
        "GRID casters on the shadowbox sun ray: <count> <distance> <step> toward the sun",
        3
    );
    args.flag("--probe-ray-casters-first", "Create the ray casters before the shadowbox");
    args.numbers("--probe-ray-casters-velocity", "Ray caster velocity <x> <y> <z>, units/s", 3);
    args.flag(
        "--sun-second-depth",
        "Retain each sun texel's second distinct raster depth (diagnostic)"
    );
    args.flag(
        "--sun-bake-footprint-probe",
        "On capture frames, write the bake's per-workgroup sun-texel footprint census to "
        "sun-footprint-<shot>.csv (stalls GPU)"
    );
    args.flag(
        "--sun-primary-probe",
        "Log the shadowbox ray's primary sun texels and the caster pixel census on "
        "auto-screenshot frames (stalls GPU)"
    );
    args.numbers(
        "--sun-primary-rect-probe",
        "Each capture frame, write the primary sun-map words (nearest plus slab extrema) "
        "under the world rectangle <x0> <y0> <x1> <y1> at the floor top to "
        "sun-primary-<shot>.csv (stalls GPU)",
        4
    );
    args.enumValue(
        "--probe-overlapping-source-mode",
        "Overlapping caster route: rigid source canvases, re-voxelized detached canvases, or "
        "shared GRID voxel sets",
        {"source", "revoxelize", "grid"},
        "source"
    );
    args.flag(
        "--probe-overlapping-source-last",
        "Create the overlapping source casters after the shadowbox instead of before it"
    );
    args.integer(
        "--probe-overlapping-source-layers",
        "Repeat the overlapping source stack this many times along the sun ray, 1..8",
        1
    );
    args.number(
        "--probe-overlapping-source-layer-step",
        "Sun-ray spacing between overlapping source layers, world units",
        0.0f
    );
    args.integer(
        "--probe-record-pool-filler",
        "Side of a flat rigid source plate that fills the sun face record pool, 0..512 (0 off)",
        0
    );
    args.numbers(
        "--probe-record-pool-filler-offset",
        "Record-pool filler translation from the shadowbox <x> <y> <z>",
        3
    );
    args.flag(
        "--probe-record-pool-filler-last",
        "Create the record-pool filler after the shadowbox casters instead of before them"
    );
    args.integer(
        "--probe-record-pool-filler-frame",
        "Create the record-pool filler at this render frame instead of at startup (0 off)",
        0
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
    args.numbers("--probe-box-offset", "Shadowbox translation offset <x> <y> <z>", 3);
    args.flag("--probe-analytic-box", "Use an analytic box for shadowbox");
    args.flag(
        "--sun-face-index-probe",
        "Dump sun face tile counters on auto-screenshot frames (stalls GPU)"
    );
    args.flag(
        "--sun-face-geometry-probe",
        "Include lossless sun geometry records with tile counters (capture-only, stalls GPU)"
    );
    args.flag(
        "--cardinal-receiver-probe",
        "Dump main-canvas texels and gather placement on auto-screenshot frames (stalls GPU)"
    );
    args.integer("--analytic-box-span", "Analytic probe X/Y extent, 1..512 (0 keeps default)", 0);
    args.integer("--analytic-box-count", "Analytic probes for index pressure, 1..128", 1);
    args.numbers(
        "--analytic-box-step",
        "World-space translation between analytic probes <x> <y> <z>",
        3
    );
    args.number("--analytic-box-yaw-step", "Yaw increment between analytic probes, radians", 0.0f);
    args.flag(
        "--probe-sdf-depth-tie",
        "With --probe-analytic-box, overlap an orange box to test equal-depth ownership"
    );
    args.flag("--probe-analytic-sphere", "Use an analytic sphere for shadowbox");
    args.enumValue(
        "--probe-analytic-shape",
        "Analytic receiver shape (sphere is also --probe-analytic-sphere)",
        {"off", "sphere", "cylinder", "cone", "torus"},
        "off"
    );
    args.number("--analytic-shape-tilt", "Analytic receiver pitch about world X, radians", 0.0f);
    args.flag("--probe-analytic-hollow", "Keep the analytic receiver on its hollow representation");
    args.numbers(
        "--probe-overlapping-source-offset",
        "Offset the external source caster from the central sun ray <x> <y> <z>",
        3
    );
    args.numbers(
        "--probe-overlapping-source-velocity",
        "Move every overlapping source caster at <x> <y> <z> units per second",
        3
    );
    args.numbers("--analytic-box-offset", "Analytic shadowbox translation offset <x> <y> <z>", 3);
    args.number("--analytic-box-yaw", "Analytic shadowbox entity yaw, radians", 0.0f);
    args.flag("--probe-analytic-blocker", "Use an analytic box for the staircase roof");
    args.flag("--probe-unblocked", "Remove the shadowocclusion wall for a direct-light control");
    args.flag(
        "--probe-external-blocker",
        "Put the shadowocclusion wall on a separate voxel object"
    );
    args.flag(
        "--probe-grid",
        "Render shadowbox, shadowocclusion and focused orbit probes through the shared GRID canvas"
    );
    args.flag(
        "--probe-single-voxel",
        "Use a single shadowbox voxel and a small receiver plate for magnified face inspection"
    );
    args.numbers("--camera-iso", "Focused capture camera offset <x> <y>", 2);
    args.flag(
        "--screen-lock-detached",
        "Opt every detached canvas into the screen-locked overlay placement (pre-#1624 scene)"
    );
    args.flag("--screen-lock-revox", "Legacy alias for --screen-lock-detached");
    args.flag(
        "--solo-revox",
        "#1619 isolation: spawn exactly one rotated DETACHED_REVOXELIZE solid, screen-locked"
    );
    args.string(
        "--only",
        "Spawn only the named entity groups (comma-separated: maingrid,gridspin,canary,revox,"
        "orbit,floor,compare,interpenetrate,smallzoom,orbitswap,shadowreceiver,shadowcaster,"
        "shadowbox,shadowattached,shadowocclusion,rigid,impulse)",
        ""
    );
    args.numbers(
        "--sweep-yaw",
        "Focused capture: interpolate camera yaw (radians) <from> <to> across <n> shots",
        3
    );
    args.numbers(
        "--sweep-pan",
        "Focused capture: camera iso <fromX> <fromY> <toX> <toY> <n> shots",
        5
    );
    args.numbers(
        "--sweep-frames",
        "Focused capture: <n> identical-camera shots <settle> frames apart (self-spin phase sweep)",
        2
    );
    args.integer("--profile-frames", "Profile N frames and exit without captures", 0);
    args.flag(
        "--no-stage-timing",
        "Profile wall-frame timing only, with GPU stage timestamps off (instrumentation control)"
    );
    args.flag(
        "--probe-assert",
        "Run the scripted probe of --only modeswitch, detach or residency; exit nonzero on failure"
    );
    args.integer(
        "--focus-part",
        "Centre one sharedparts part (0=lprism, 1=cube, 2=grounded) alone on screen",
        -1
    );
    args.integer(
        "--parts-count",
        "sharedparts measurement fixture: N spinning cubes in one canvas (max 48)",
        0
    );
    args.flag(
        "--separate-canvases",
        "With --parts-count: give every cube a canvas of its own instead"
    );
    args.enumValue(
        "--debug-overlay",
        "Force a render debug overlay for the run "
        "(none|ao|light_level|shadow|surface_shadow|peraxis_id|peraxis_origin|peraxis_margin|unlit|"
        "normals|"
        "receiver_position)",
        {"none",
         "ao",
         "light_level",
         "shadow",
         "peraxis_id",
         "peraxis_origin",
         "peraxis_margin",
         "unlit",
         "normals",
         "receiver_position",
         "surface_shadow"},
        "none"
    );
    args.string(
        "--depth-probe",
        "Log composite depth each frame at framebuffer pixel X,Y (#1910)",
        ""
    );
    args.string(
        "--depth-probe-assert",
        "Composite regression guard at framebuffer pixel: X,Y = depth-write guard "
        "(#1957); X,Y,tier=N = per-trixel-priority tier guard (#1960). Emits PASS|FAIL",
        ""
    );
}

// Read the parsed flags back into state.settings_ after IREngine::init. The
// trailing sweep latch (disable auto-yaw) must run before readConfig() so
// config.lua can't re-enable it.
void applyArgs(CanvasStressState &state) {
    IRArgs::Parser &args = IREngine::args();
    state.settings_.hoverCanarySession_ = args.getEnum("--gui-session") == "hover_canary";
    state.settings_.cameraYaw_ = args.getFloat("--yaw");
    state.settings_.spatialView_ = args.getFlag("--spatial-view");
    state.settings_.cameraElevation_ = args.getFloat("--elevation");
    state.settings_.cameraRoll_ = args.getFloat("--roll");
    // Force base subdivisions when requested. 0 leaves the engine
    // default (1) untouched, so a flagless run stays byte-identical.
    state.settings_.subdivisions_ = args.getInt("--subdivisions");
    state.settings_.probeAssert_ = args.getFlag("--probe-assert");
    state.settings_.initialZoom_ = args.getFloat("--zoom");
    state.settings_.initialZoomSetByCli_ = args.wasProvided("--zoom");
    if (args.wasProvided("--auto-rotate")) {
        state.settings_.autoRotate_ = true;
        state.settings_.autoRotateSetByCli_ = true;
    }
    if (args.wasProvided("--no-auto-rotate")) {
        state.settings_.autoRotate_ = false;
        state.settings_.autoRotateSetByCli_ = true;
    }
    state.settings_.fullRotate_ = args.getFlag("--full-rotate");
    state.settings_.noSpin_ = args.getFlag("--no-spin");
    if (args.wasProvided("--frozen-pose")) {
        state.settings_.frozenPose_ = true;
        state.settings_.frozenPoseRad_ = args.getFloat("--frozen-pose");
    }
    state.settings_.noLighting_ = args.getFlag("--no-lighting");
    if (args.getFlag("--screen-lock-detached") || args.getFlag("--screen-lock-revox")) {
        state.settings_.screenLockDetached_ = true;
    }
    if (args.getFlag("--solo-revox")) {
        state.settings_.soloRevox_ = true;
        // The solo harness spawns no floor to depth-sort against, and its
        // committed reference crops are of the screen-locked overlay path —
        // keep the lone L-prism screen-locked rather than inheriting the
        // world-placed default.
        state.settings_.screenLockDetached_ = true;
    }
    state.settings_.modeSwitchProbe_ =
        state.settings_.probeAssert_ && groupRequested(state, kGroupModeSwitch);
    IR_ASSERT(
        !state.settings_.probeAssert_ || groupRequested(state, kGroupModeSwitch) ||
            groupRequested(state, kGroupDetach) || groupRequested(state, kGroupResidency),
        "--probe-assert requires --only modeswitch, detach or residency"
    );
    IR_ASSERT(
        !(groupRequested(state, kGroupDetach) && groupRequested(state, kGroupResidency)),
        "--only detach and --only residency each own the probe clock; run them separately"
    );
    if (groupRequested(state, kGroupSharedParts) || groupRequested(state, kGroupDetach) ||
        groupRequested(state, kGroupResidency)) {
        // The composite fixtures are framed for a fixed camera: the shots are
        // references, the residency pan runs along the screen-horizontal.
        state.settings_.autoRotate_ = false;
        state.settings_.autoRotateSetByCli_ = true;
    }
    state.settings_.profileFrames_ = args.getInt("--profile-frames");
    state.settings_.autoProfile_ =
        args.autoProfileFrames() > 0 || state.settings_.profileFrames_ > 0;
    if (args.wasProvided("--debug-overlay")) {
        state.settings_.debugOverlay_ =
            IRRender::debugOverlayModeFromString(args.getEnum("--debug-overlay").c_str());
    }
    if (args.wasProvided("--depth-probe")) {
        ivec2 pixel;
        if (IRPrefab::DepthProbe::parsePixelArg(
                args.getString("--depth-probe"),
                pixel,
                "--depth-probe"
            )) {
            state.settings_.depthProbeSet_ = true;
            state.settings_.depthProbePixel_ = pixel;
        }
    }
    if (args.wasProvided("--depth-probe-assert")) {
        applyDepthProbeAssert(state, args.getString("--depth-probe-assert"));
    }
    if (args.wasProvided("--sweep-yaw")) {
        const std::vector<float> &v = args.getFloats("--sweep-yaw");
        state.settings_.sweepYawFrom_ = v[0];
        state.settings_.sweepYawTo_ = v[1];
        state.settings_.sweepYawCount_ = static_cast<int>(v[2]);
    }
    if (args.wasProvided("--sweep-pan")) {
        const auto &v = args.getFloats("--sweep-pan");
        state.settings_.sweepPanFrom_ = vec2(v[0], v[1]);
        state.settings_.sweepPanTo_ = vec2(v[2], v[3]);
        state.settings_.sweepPanCount_ = static_cast<int>(v[4]);
    }
    if (args.wasProvided("--sweep-frames")) {
        const std::vector<float> &v = args.getFloats("--sweep-frames");
        state.settings_.sweepFramesCount_ = static_cast<int>(v[0]);
        state.settings_.sweepFramesSettle_ = static_cast<int>(v[1]);
    }
    if (state.settings_.sweepYawCount_ > 0 || state.settings_.sweepFramesCount_ > 0 ||
        state.settings_.sweepPanCount_ > 0) {
        // Sweep captures isolate one moving variable; continuous camera auto-yaw
        // would otherwise drift the pose during the settle frames and confound
        // the sweep.
        state.settings_.autoRotate_ = false;
        state.settings_.autoRotateSetByCli_ = true;
    }
}

} // namespace CanvasStress
