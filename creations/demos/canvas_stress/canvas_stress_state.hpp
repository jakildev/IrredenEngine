#ifndef CANVAS_STRESS_STATE_H
#define CANVAS_STRESS_STATE_H

#include <irreden/ir_entity.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/ir_script.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_video.hpp>
#include <irreden/render/gui_test_assertions.hpp>
#include <irreden/update/components/component_angular_velocity.hpp>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <string>
#include <vector>

// The mutable state canvas_stress's entry file owns: one CanvasStressState
// instance, passed by reference to whatever is extracted out of main.cpp.
// Types and the constants more than one unit reads; the header defines no object.

namespace CanvasStress {

// Opt-in groups stay out of the default scene so manifest shots remain byte-identical.
enum SpawnGroup : std::uint32_t {
    kGroupMainGrid = 1u << 0,
    kGroupGridSpin = 1u << 1,
    kGroupCanary = 1u << 2,
    kGroupReVox = 1u << 3,
    kGroupOrbit = 1u << 4,
    kGroupFloor = 1u << 5,
    kGroupCompare = 1u << 6,
    kGroupInterpenetrate = 1u << 7,
    kGroupSmallZoom = 1u << 8,
    kGroupOrbitSwap = 1u << 9,
    kGroupShadowReceiver = 1u << 10,
    kGroupShadowCaster = 1u << 11,
    kGroupShadowBox = 1u << 12,
    kGroupShadowAttached = 1u << 13,
    kGroupShadowOcclusion = 1u << 14,
    kGroupRigid = 1u << 15,
    kGroupModeSwitch = 1u << 16,
    kGroupImpulse = 1u << 17,
    kGroupSharedParts = 1u << 18,
    kGroupDetach = 1u << 19,
    kGroupResidency = 1u << 20,
};

struct CanvasStressSettings {
    int mainGridSize_ = 5;
    int detachedCount_ = 5;
    float initialZoom_ = 1.0f;
    // Base voxel-render subdivision factor (m_vrs). 0 = leave the engine default
    // (1) untouched; > 0 forces IRRender::setVoxelRenderSubdivisions at init. The
    // detached small/low-zoom gap class only reproduces at baseSub > 1
    // (at baseSub == 1 effSub floors at 1 below zoom 1, so the detached canvas
    // already rasters at sub 1 — nothing to coarsen and no gaps). Set --subdivisions 8
    // to reproduce the gap class on the orbit-ring re-voxelize shapes.
    int subdivisions_ = 0;
    float cameraYaw_ = 0.0f;
    bool spatialView_ = false;
    float cameraElevation_ = IRMath::OrbitAngles{}.elevation_;
    float cameraRoll_ = 0.0f;
    bool autoRotate_ = true;
    bool hoverCanarySession_ = false;
    bool fullRotate_ = false;
    bool noSpin_ = false;
    // Diagnostic (gridspin gap isolation): freeze the GRID spin cubes at a fixed
    // rotation (frozenPoseRad_ about each cube's own kGridSpinAxes axis) with zero
    // self-spin, so a camera-yaw sweep varies ONLY the camera direction against a
    // constant cube pose — the clean isolation for "which camera directions gap
    // worst" (round-to-cell-pit vs per-axis-scatter). Off unless --frozen-pose is
    // given (frozenPose_ stays false, frozenPoseRad_ unused); a flagless run is
    // byte-identical.
    bool frozenPose_ = false;
    float frozenPoseRad_ = 0.0f;
    bool noLighting_ = false;
    // Solo isolation harness. Spawns exactly ONE
    // rotated DETACHED_REVOXELIZE solid — the multi-color L-prism at its
    // off-cardinal initialRotation — and nothing else (no floor, no main grid,
    // no GRID spin cubes, no canary cubes, no second proof solid, no orbit
    // ring). Discriminates cross-canvas clobber (renders alone, breaks with
    // neighbours) from a single-canvas mode-1 chain defect (breaks alone too).
    bool soloRevox_ = false;
    // OFF by default: every detached canvas in the demo rides the
    // world-placed engine default and depth-sorts against the SDF floor.
    // Pass --screen-lock-detached (alias --screen-lock-revox) to opt
    // them ALL into C_EntityCanvas::screenLocked_ AND keep the canaries at
    // z = 0 — the fixed-depth overlay scene, the regression canary for the
    // screen-locked opt-out path.
    bool screenLockDetached_ = false;
    // Diagnosis harness. `--only <group>[,<group>...]` spawns only the
    // named entity groups (maingrid, gridspin, canary, revox, orbit, floor);
    // 0 means no filter (default run, byte-identical). Several OPT-IN groups never
    // appear in the default run: "compare" (the unified-rotation labeled
    // side-by-side); "interpenetrate" (the per-trixel-priority depth
    // override — `--only interpenetrate` isolates two detached units, the far one
    // ROTATED and tagged a per-trixel tier so it renders in front of the near one,
    // proving the carrier survives the re-voxelize MODE 1 fill);
    // "smallzoom" (the small/low-zoom gap repro); and "orbitswap" (the
    // per-ENTITY priority-swap companion — the far unit's C_EntityCanvas::
    // depthPriority_ lifts it in front at tier 1).
    //
    // The sweep flags replace the base auto-screenshot suite with a focused capture run and force
    // --no-auto-rotate so the swept variable is the only one moving:
    // `--sweep-yaw <from> <to> <n>` interpolates camera yaw (radians) across n
    // shots (brackets a rebracket threshold, e.g. 0.6→0.95 across π/4);
    // `--sweep-frames <n> <settle>` captures n identical-camera shots `settle`
    // frames apart so entity self-spin phase is the swept variable (octahedral
    // corner-threshold capture).
    std::uint32_t onlyGroups_ = 0;
    float sweepYawFrom_ = 0.0f;
    float sweepYawTo_ = 0.0f;
    int sweepYawCount_ = 0;
    IRMath::vec2 sweepPanFrom_{};
    IRMath::vec2 sweepPanTo_{};
    int sweepPanCount_ = 0;
    int sweepFramesCount_ = 0;
    int sweepFramesSettle_ = 0;
    bool autoProfile_ = false;
    int profileFrames_ = 0;
    int profileFrameCount_ = 0;
    // `--debug-overlay <mode>` forces a render debug overlay for the whole run
    // (none|ao|light_level|shadow|peraxis_id|peraxis_origin|peraxis_margin|unlit|normals|receiver_position).
    // This captures with `--debug-overlay shadow` so cast shadows read magenta
    // and render-shadow-metric.py can classify the swiss-cheese / dithering
    // signature. The run-global form keeps the shared
    // AutoScreenshotShot table backend-agnostic — a per-shot overlay field is
    // deferred to future structural-gate work. NONE leaves the live
    // pipeline untouched, so a flagless run is byte-identical.
    IRRender::DebugOverlayMode debugOverlay_ = IRRender::DebugOverlayMode::NONE;
    // `--depth-probe X,Y`: each frame, read back and log the real
    // composite depth-test value at main-framebuffer texture pixel (X,Y) —
    // top-left origin, in framebuffer-texture space (the size logged at canvas
    // creation), not window/screenshot pixels. Off by default; when off no probe
    // system is registered, so a flagless run is byte-identical. Used to
    // root-cause a detached-vs-floor depth crossing in this demo (the
    // floating canary cube clips behind the SDF floor at high zoom).
    bool depthProbeSet_ = false;
    IRMath::ivec2 depthProbePixel_{0, 0};
    // `--depth-probe-assert X,Y[,tier=N]`: the composite
    // regression guard. Two forms, both emitting a single
    // `[depth-probe-assert] … result=PASS|FAIL` verdict line:
    //   - `X,Y` — DEPTH-WRITE guard: PASS iff the composite stored a
    //     non-background depth at (X,Y), i.e. the detached-canvas composite WROTE
    //     the depth attachment there. Aim it at a texel inside a world-placed
    //     detached solid (canonical:
    //     `--only canary --no-spin --no-auto-rotate --depth-probe-assert 321,511`,
    //     which the canary covers on both backends). FAILs if a future pass
    //     disables the composite depth-write.
    //   - `X,Y,tier=N` — per-trixel-priority TIER guard: PASS iff the
    //     composite winner at (X,Y) decodes to tier N. This is the
    //     positive ENABLED-path gate the per-trixel carrier needs (the
    //     deterministic headless tier gate — byte-identity at default priority 0
    //     cannot prove the carrier works). Canonical:
    //     `--only interpenetrate --no-spin --no-auto-rotate --depth-probe-assert <overlap>,tier=2`,
    //     where the far priority unit holds a fixed non-cardinal pose (MODE 1) so
    //     the overlap reads a deterministic `tier=2`; without the tier carrier it
    //     decodes `tier=0` and FAILs.
    // `depthProbeAssertTier_` is -1 for the depth-write form, >= 0 for the tier
    // form. Off by default; registers no system when unset, so a flagless run is
    // byte-identical.
    bool depthProbeAssertSet_ = false;
    IRMath::ivec2 depthProbeAssertPixel_{0, 0};
    int depthProbeAssertTier_ = -1;
    // readConfig() runs AFTER applyArgs() (it needs IREngine::init), so config
    // values would otherwise clobber explicit CLI flags. Latch CLI intent so
    // config only supplies defaults when the corresponding flag is absent.
    bool initialZoomSetByCli_ = false;
    bool autoRotateSetByCli_ = false;
    // `--probe-assert`: run the requested opt-in group's scripted probe and exit
    // nonzero on failure. Each of modeswitch, detach and residency owns one.
    bool probeAssert_ = false;
    // Set by the detach and residency probes on any failed frame.
    bool compositeProbeFailed_ = false;
    bool modeSwitchProbe_ = false;
    bool modeSwitchProbeFailed_ = false;
    bool modeSwitchCaptureProbePending_ = false;
    IRScript::LuaScript *modeSwitchScript_ = nullptr;
    IREntity::EntityId modeSwitchEntity_ = IREntity::kNullEntity;
    // The focused GRID orbit set the --grid-capacity-probe line reports.
    IREntity::EntityId gridCapacitySet_ = IREntity::kNullEntity;
    int modeSwitchBaselineCanvasCount_ = 0;
};

constexpr int kDetachPartCount = 3;

// Per-entity continuous spin for DETACHED canvases. 0.4° / frame
// base rate scales by (i + 1) so adjacent canvases visibly de-sync within
// the auto-screenshot capture window. The slowest entity completes a full
// rotation in ~900 frames (~15 s at 60 fps); the fastest is ~5×.
constexpr float kDetachedSpinBaseRadPerFrame = IRMath::kPi / 450.0f;

constexpr IRMath::ivec3 kReVoxSolidSize{12, 12, 12}; // base box; the L is carved from it
// The shadow floor's centre and thickness; its top is half a thickness above.
constexpr float kFloorZ = 4.0f; // a few u below the spin-cube bottoms (z=0)
constexpr float kFloorThickness = 4.0f;
constexpr IRMath::vec3 kHoverCanaryWorldPos{0.0f, 0.0f, -48.0f};
// Keep the full rotated 12-cell cube above the floor at z=2.
constexpr float kReVoxProbeHeight = -12.0f;
// ~0.5° / frame — full revolution in ~720 frames; slow enough to read as a
// smooth true-3D tumble, not a strobe.
constexpr float kReVoxSpinPerFrame = IRMath::kPi / 360.0f;

// ── Angular-impulse region (`--only impulse`) ───────────────────────
// One DETACHED_REVOXELIZE solid and one GRID solid sit at rest, take a single
// C_AngularVelocity impulse at UPDATE tick kImpulseKickTick, spin, and decay to
// a stop. The capture replaces the base suite with two shots kImpulseSettleFrames
// apart: `impulse_midspin` lands a few ticks after the kick, `impulse_settled`
// after the rate has snapped to rest. With the manifest pass's 6-frame warmup
// the shots fall near ticks 126 and 246, either side of the tick the impulse
// comes to rest on (kImpulseRestTick).
constexpr int kImpulseKickTick = 100;
constexpr int kImpulseSettleFrames = 120;
constexpr float kImpulseRadPerFrame = 0.2f;
constexpr float kImpulseDampingPerFrame = 0.06f;

constexpr int kImpulseRestTick =
    kImpulseKickTick +
    IRComponents::C_AngularVelocity::ticksToRest(kImpulseRadPerFrame, kImpulseDampingPerFrame);
static_assert(
    kImpulseKickTick < kImpulseSettleFrames && kImpulseSettleFrames < kImpulseRestTick,
    "impulse_midspin must land after the kick and before the impulse rests"
);
static_assert(
    kImpulseRestTick <= 2 * kImpulseSettleFrames,
    "impulse_settled must land after the impulse rests"
);

// Stand-in for "an impulse when clicked": counts UPDATE ticks down, then kicks
// the entity's own C_AngularVelocity once.
struct C_ImpulseKick {
    int ticksUntilKick_ = 0;
    IRMath::vec3 axis_ = IRMath::vec3(0.0f, 0.0f, 1.0f);
    float radiansPerFrame_ = 0.0f;
};

struct CompositeHost {
    IREntity::EntityId entity_ = IREntity::kNullEntity;
    IREntity::EntityId canvas_ = IREntity::kNullEntity;
};

struct DetachPart {
    IREntity::EntityId entity_ = IREntity::kNullEntity;
    // Last span the part held in the host pool. A host still resampling it
    // after the part left is the double draw.
    std::size_t hostedStart_ = 0;
    std::size_t hostedCount_ = 0;
    int hostedFrames_ = 0;
    int freeFrames_ = 0;
};

struct CompositeProbeState {
    CompositeHost detachHost_{};
    DetachPart detachParts_[kDetachPartCount]{};
    int updateTick_ = 0;
    int renderFrames_ = 0;
    bool finished_ = false;

    std::vector<IREntity::EntityId> residents_;
    int liveMin_ = std::numeric_limits<int>::max();
    int liveMax_ = 0;
    int onScreenChecks_ = 0;
    int onScreenResidentChecks_ = 0;
    int onScreenGridChecks_ = 0;
};

// Mutates only through the one instance in main.cpp. Not copyable: the hover
// canary shot holds a pointer to a sibling member.
struct CanvasStressState {
    CanvasStressState() = default;
    CanvasStressState(const CanvasStressState &) = delete;
    CanvasStressState &operator=(const CanvasStressState &) = delete;

    CanvasStressSettings settings_{};
    int autoWarmupFrames_ = 0;
    // Record-pool filler deferred to a render frame, so one running scene crosses
    // the pool's capacity after its sufficient-capacity frames were captured.
    std::function<void()> spawnRecordPoolFiller_;
    int recordPoolFillerFrame_ = 0;
    int recordPoolFillerFramesSeen_ = 0;
    int autoRecordFrames_ = 0; // 0 = --auto-record not requested
    IREntity::EntityId hoverCanary_ = IREntity::kNullEntity;
    // First moving overlapping-source caster and its undisplaced spawn point; capture
    // frames log its offset in --probe-overlapping-source-offset units.
    IREntity::EntityId probeDriftLead_ = IREntity::kNullEntity;
    IRMath::vec3 probeDriftOrigin_{};
    // Raster-only sun-depth fixture: the shadowbox ray the primary probe reads and
    // the GRID casters whose canvas pixels the capture census counts.
    IRMath::vec3 sunPrimaryProbeWorld_{};
    IREntity::EntityId lowerRayCaster_ = IREntity::kNullEntity;
    std::vector<IREntity::EntityId> rayCasters_;
    IRSystem::SystemId hoverDetectSystem_ = IRSystem::kNullSystemId;
    IRVideo::GuiInputEvent hoverCanaryMove_{
        0, IRVideo::GuiInputEvent::Type::MOVE, IRMath::ivec2(0)
    };
    IRVideo::GuiTestShot hoverCanaryShot_{
        {1.0f, IRMath::vec2(0.0f), 0.0f, "hover_canary"}, &hoverCanaryMove_, 1
    };
    IRPrefab::GuiTest::LatchState hoverCanaryLatch_;
    std::vector<IRPrefab::GuiTest::Assertion> hoverCanaryAssertions_;
    // Combined shot table (base SO(3) suite + the re-voxelize framing shots),
    // built at runtime in initSystems because the re-voxelize shots' camera-iso
    // positions are derived from world positions. Lives in the state so it
    // outlives the game loop, per the AutoScreenshotConfig lifetime contract.
    std::vector<IRVideo::AutoScreenshotShot> allShots_;
    // Generated sweep-shot labels need stable storage for the
    // AutoScreenshotShot `const char *label_` lifetime contract. Reserved to its
    // final size before any push so c_str() pointers never move.
    std::vector<std::string> sweepShotLabels_;
    CompositeProbeState composite_{};
};

// Whether `--only` named `group`. An unfiltered run requests none.
inline bool groupRequested(const CanvasStressState &state, std::uint32_t group) {
    return (state.settings_.onlyGroups_ & group) != 0u;
}

// Whether `group` spawns: an unfiltered run enables every group.
inline bool groupEnabled(const CanvasStressState &state, std::uint32_t group) {
    return state.settings_.onlyGroups_ == 0u || groupRequested(state, group);
}

} // namespace CanvasStress

#endif /* CANVAS_STRESS_STATE_H */
