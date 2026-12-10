#ifndef FOG_DEMO_FOG_DEMO_STATE_H
#define FOG_DEMO_FOG_DEMO_STATE_H

#include <irreden/ir_entity.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_video.hpp>
#include <irreden/render/components/component_canvas_fog_of_war.hpp>
#include <irreden/render/fog_of_war.hpp>

#include <array>
#include <cstdint>
#include <vector>

// The state `main.cpp` keeps in its one `FogDemo::State` instance: the mode
// flags, probe frame counters and probe entity handles each --flag scene
// drives. This header declares types only; the instance lives in the entry
// file's anonymous namespace, and code that moves out of it takes the state
// by reference.
namespace FogDemo {

constexpr int kWorldPanFloorSegments = 11;
constexpr int kLosBenchTargetsPerAxis = 16;
constexpr int kLosBenchTargetCount = kLosBenchTargetsPerAxis * kLosBenchTargetsPerAxis;

// FOG-BODY-PROBE: per fixture body, the luminance ratio after fog over before
// fog on the body's carrier texels, the texels whose recovered world z is
// past the ceiling, and the texels carrying the cut-face bit. The "before"
// colours come from a snapshot taken immediately ahead of FOG_TO_TRIXEL on
// the frame preceding the readback frame; the "after" colours, carriers and
// depths are read at the render front the next frame, as FOG-ID-PROBE does,
// so both halves describe the same frame.
struct BodyProbeSubject {
    const char *label_;
    IREntity::EntityId entity_;
    IREntity::EntityId carrierEntity_ = IREntity::kNullEntity;
};
enum class GhostPolicyRoute : std::uint8_t { RIGID, SKINNED, SHAPE, CANVAS };
struct GhostPolicyProbeSubject {
    GhostPolicyRoute route_;
    IREntity::EntityId entity_;
    IREntity::EntityId carrierEntity_;
    bool ghost_;
};

// --occlusion=<scene>: line-of-sight fog. Static, marker-free scenes on the
// shared ground slab (top voxel centre 4, drawn top plane 4) with every vision
// circle gated at eye height kOcclusionEyeHeight above kOcclusionGroundZ
// (E.z = 3, one unit above the slab top). The ridge is a voxel wall on the
// slab — an even-sized set at x -0.5..0.5, y -7.5..7.5, z -0.5..2.5, drawn at
// the shots' subdivision as the boxes x -0.5..1.5, y -7.5..8.5 with its top
// plane at -0.5, four and a half units above the ground — the only occluder in
// the ground scenes; the grid stays unexplored so only the discs reveal. The
// warmup frames render at subdivision 1, which snaps the half-integer set to
// x 0..2, y -7..9, top plane 0, so there the high-ground observer stands on
// the ridge's -X edge and only the +X ground is shadowed:
//   ground           observer on the ground at -X: the near ground and the
//                    ridge's facing wall reveal, the ridge top (the eye is
//                    below it) and the ground behind the ridge (+X) stay black
//   high-ground      the observer stands on the ridge top, the eye 1.5 above
//                    it: the far ground reveals past six units from the
//                    ridge's far edge, the strip in its own shadow stays dark
//   blocker          the ridge is an SDF box with C_LightBlocker{blocksLOS_}
//   blocker-inert    the same box with blocksLOS_ = false: nothing occludes
//   two-sources      a long wall between two gated sources offset in y: each
//                    reveals only its own side
//   flat             the slab alone: the gated disc reveals exactly as an
//                    ungated one would
//   ground-los-off   the ground scene with LOS off (the img_diff control)
//   column-top       two plateaus and two gated sources: a wall under a
//                    revealed plateau top is revealed with it
enum class OcclusionScene {
    NONE,
    GROUND,
    HIGH_GROUND,
    BLOCKER,
    BLOCKER_INERT,
    TWO_SOURCES,
    FLAT,
    GROUND_LOS_OFF,
    COLUMN_TOP,
};

struct AutoCaptureState {
    int warmupFrames_ = 0; // 0 = --auto-screenshot not requested
    int settleFrames_ = 0;
    // --auto-profile [N]: N render frames (default 300) with per-system frame
    // timing and GPU stage timing on, then exit; the World writes
    // save_files/profile_report.txt on shutdown.
    int profileFrames_ = 0;
    int profileCount_ = 0;
};

struct LuaFogProbeState {
    bool selftest_ = false;
    bool capSelftestDone_ = false;
    bool setupSelftestDone_ = false;
    int probePhase_ = 0;
    IREntity::EntityId probeEntity_ = IREntity::kNullEntity;
};

struct MovingObserverState {
    bool enabled_ = false; // --moving-observer: per-frame analytic vision circle
    int frame_ = 0;        // deterministic frame index for the orbit
};

struct PlayerWalkState {
    bool enabled_ = false;        // --player-walk: walking detached player + tracking vision circle
    int frame_ = 0;               // deterministic per-frame index for the walk
    IREntity::EntityId entity_{}; // the moving marker, repositioned each frame
};

struct EdgeState {
    bool zoom_ = false;         // --edge-zoom
    bool sdfBlocker_ = false;   // --edge-sdf-blocker
    bool smooth_ = false;       // --edge-smooth
    bool zCost_ = false;        // --edge-zcost
    bool zCostAsym_ = false;    // --edge-zcost-asym
    bool zCostCeiling_ = false; // --edge-zcost-ceiling
    // --edge-yaw-sweep: the edge-zoom cross-section under CONTINUOUS
    // camera yaw. Reuses the static --edge-zoom scene (same boundary voxel objects +
    // origin vision circle) but steps the camera Z-yaw in fine increments inside one
    // cardinal quadrant (residual yaw 0.05..0.70 rad < π/4, constant visible-face
    // triplet) so the per-axis rotation route (perAxisRoute 1/2/3) drives the raster.
    // The headline check: a boundary-cut object must keep its FILLED interior
    // cross-section through the whole sweep — no holes opening/closing, no flicker —
    // the same wall the cardinal --edge-zoom shots show at yaw 0. Built dynamically
    // (one shot per step) because the auto-screenshot harness applies shot.yawRadians_
    // via Camera::setYaw per shot. jitter_probe the sequence to score temporal
    // stability. Implies --edge-zoom (it owns the scene).
    bool yawSweep_ = false; // --edge-yaw-sweep
    std::vector<IRVideo::AutoScreenshotShot> yawSweepShots_;
    std::vector<std::array<char, 40>> yawSweepShotLabels_;
};

// --detached-edge (filled cross-section on a DETACHED canvas):
// the SAME static origin vision circle as --edge-zoom, but the boundary-
// straddling object is a WORLD-PLACED DETACHED_REVOXELIZE solid (its own canvas +
// pool, composited by ENTITY_CANVAS_TO_FRAMEBUFFER) instead of a GRID voxel set. A
// detached canvas carries no fog of its own, so this validates that the WORLD fog
// + observers thread into its STAGE_1/STAGE_2 dispatch and each voxel's WORLD
// column is recovered from worldCellOffset (detachedWorldReceive) — the solid
// cross-sections against the world boundary exactly like the GRID twin, instead of
// rendering whole (no fog) or fully black. Identity rotation keeps the re-voxelize
// raster on its deterministic SOURCE path (a spinning solid round-to-cell
// speckles); the cut-face code is rotation-agnostic, so the static pose
// proves the mechanism deterministically.
struct DetachedState {
    bool edge_ = false;        // --detached-edge
    bool body_ = false;        // --detached-body
    bool bodyHidden_ = false;  // --detached-body-hidden
    bool bodyNoSolid_ = false; // --detached-body-no-solid
    bool exempt_ = false;      // --detached-exempt
    bool fieldHidden_ = false; // --detached-field-hidden
    IREntity::EntityId canvasOwner_ = IREntity::kNullEntity;
};

struct MiscState {
    // --fog-debug-color: paint fully unexplored matter magenta instead of black, so
    // matter the fog pass paints reads apart from matter the raster removed (the
    // black background shows through both otherwise). Under --edge-zcost-ceiling it
    // also arms the FOG-PAINT-PROBE: one readback after warmup that counts the
    // central pillar's texels (entity-id low word) and how many carry the debug
    // colour within kFogPaintProbeTolerance per channel. A pillar whose above-ceiling
    // voxels are painted rather than dropped reads a large painted fraction.
    bool fogDebugColor_ = false;   // --fog-debug-color
    bool perAxisOverflow_ = false; // --peraxis-overflow
    bool lightingDensityCheck_ = false;
    int fogPaintProbeFrame_ = 0;
    bool fogPerAxisProbeDone_ = false;
    bool noSunShadows_ = false; // --no-sun-shadows
};

struct WorldPanState {
    bool enabled_ = false;
    std::array<IREntity::EntityId, kWorldPanFloorSegments> floor_{};
};

struct DepthSlabState {
    bool enabled_ = false;
    IREntity::EntityId in_ = IREntity::kNullEntity;
    IREntity::EntityId out_ = IREntity::kNullEntity;
};

struct ManySourcesState {
    bool enabled_ = false;
    int fieldTier_ = 0;
};

struct ChannelProbeState {
    bool enabled_ = false;
    IREntity::EntityId matchedBody_ = IREntity::kNullEntity;
    IREntity::EntityId defaultBody_ = IREntity::kNullEntity;
    IREntity::EntityId field_ = IREntity::kNullEntity;
};

struct ExploredDecayState {
    bool enabled_ = false;
    std::uint64_t clockMs_ = 0;
    IREntity::EntityId memory_ = IREntity::kNullEntity;
    IREntity::EntityId shielded_ = IREntity::kNullEntity;
    IREntity::EntityId visible_ = IREntity::kNullEntity;
    IREntity::EntityId eighthMatch_ = IREntity::kNullEntity;
    IREntity::EntityId eighthDisjoint_ = IREntity::kNullEntity;
    IREntity::EntityId ninthMatch_ = IREntity::kNullEntity;
    IREntity::EntityId ninthDisjoint_ = IREntity::kNullEntity;
    IREntity::EntityId far_ = IREntity::kNullEntity;
    IREntity::EntityId overflow_ = IREntity::kNullEntity;
};

// --entity-reveal: fog BODY subjects under the --edge-zcost-ceiling hard
// ceiling. One screen row (x + y = 0) of equal-height bodies rising past the
// ceiling, each pair side by side so its crops compare like for like: an
// untagged pillar (adopted as a BODY) and a governed one, two BODY SDF boxes,
// a hidden BODY box with a co-located FIELD control, a governed pillar whose
// anchor is inside the disc while its outer columns cross the XY rim, and a
// FIELD control column whose outer columns straddle the rim too. A governed
// pillar outside every circle stays hidden; an EXEMPT pillar outside every
// circle renders whole. Row offsets are along (1, -1); kEntityRevealSpacing
// leaves a 2-unit gap between the 4-wide footprints. Slot 0 lands screen-right,
// and each crop frames one whole body at the 2560x1440 zoom-6 shot.
struct EntityRevealState {
    bool enabled_ = false;  // --entity-reveal
    bool softEdge_ = false; // --entity-reveal-soft-edge
    IREntity::EntityId probe_ = IREntity::kNullEntity;
    int probeFrame_ = 0;
};

struct BodyProbeState {
    std::vector<BodyProbeSubject> subjects_;
    std::vector<IRMath::Color> beforeColors_;
    int beforeFrame_ = 0;
    int frame_ = 0;
};

struct GhostPolicyState {
    bool enabled_ = false;
    int frame_ = 0;
    std::vector<GhostPolicyProbeSubject> probeSubjects_;
};

// --ceiling-treatment: the reveal-surface ceiling on FIELD columns. A soft
// disc (so the radial rim lift and cap stay off) from an observer on the
// slab's top plane, capped by a soft ceiling kCeilingHeight above it that
// fades over kCeilingFade; a centre and a rim FIELD column of equal height,
// so the band falls at the same dzUp in both, and a governed BODY twin
// anchored under the ceiling that renders whole. Unexplored matter is
// painted the debug colour. --reveal-treatment adds the canvas treatment
// (dissolve density kRevealTreatmentDensity, cap tone kRevealTreatmentTone);
// without it the same rows are the untreated control. The cardinal shot runs
// FOG-SURFACE-PROBE; the yaw shot renders through the per-axis routes. With
// --occlusion=high-ground --los-softness, --reveal-treatment instead treats
// the soft line-of-sight band on the ground slab (FOG-SURFACE-PROBE too).
struct CeilingState {
    bool treatment_ = false; // --ceiling-treatment
    bool shadow_ = false;    // --ceiling-shadow
    bool hard_ = false;
    bool shadowGrid_ = false;
    float phase_ = 0.0f;
    bool revealTreatment_ = false; // --reveal-treatment
    bool shadowCurved_ = false;
    IREntity::EntityId centreColumn_ = IREntity::kNullEntity;
    IREntity::EntityId rimColumn_ = IREntity::kNullEntity;
    IREntity::EntityId bodyTwin_ = IREntity::kNullEntity;
    IREntity::EntityId shadowControl_ = IREntity::kNullEntity;
    std::vector<IRMath::uvec2> uncutCarriers_;
    std::vector<int> uncutDistances_;
    std::vector<IRMath::uvec2> staticCarriers_;
    std::vector<int> staticDistances_;
    int yawProbeFrame_ = 0;
    std::array<std::vector<IRMath::uvec2>, 3> yawCore_;
    IREntity::EntityId pillar_ = IREntity::kNullEntity;
};

struct SurfaceProbeState {
    int frame_ = 0;
    // The fog output of the frame ahead of the probed one, rendered with the
    // treatment off: the control half of the ceiling probe's treatment diff.
    std::vector<IRMath::Color> controlColors_;
};

// probeCeilingShadow's composited reading: whether the fixture's frames take a
// surface route, the sun-shadow setting it restores, and the main framebuffer
// colours of the frame it drew with sun shadows off, in texture row order.
struct ShadowProbeState {
    int frame_ = 0;
    bool composited_ = false;
    bool sunShadows_ = true;
    std::vector<IRMath::Color> unshadowedFrame_;
};

struct OcclusionState {
    OcclusionScene scene_ = OcclusionScene::NONE;
    // --los-softness: every gated --occlusion source grades its verdict over this
    // clearance band (world units); 0 keeps the hard gate.
    float losSoftness_ = kFogLosHardGate;
    IREntity::EntityId slab_ = IREntity::kNullEntity;
    // One-shot point-query probe for the --occlusion scenes: after warmup, ask
    // `IRPrefab::Fog::lineOfSight` — which rebuilds its own column view and needs
    // no registered vision circle — whether the ground observer's eye sees the
    // ground in front of the ridge and behind it, and log both verdicts.
    int probeFrame_ = 0;
    IREntity::EntityId columnTopPlateau_ = IREntity::kNullEntity;
    IREntity::EntityId columnTopControl_ = IREntity::kNullEntity;
};

// The capture frame's two controls, taken at the shot pose: the fog output
// of the frame ahead of it, rendered with the treatment off, and the capture
// frame's lit composite ahead of the fog pass.
struct HoleProbeState {
    int frame_ = 0;
    std::vector<IRMath::Color> controlColors_;
    std::vector<IRMath::Color> beforeColors_;
};

struct LosBenchState {
    bool enabled_ = false;
    int frameCount_ = 0;
    std::array<IRMath::vec3, kLosBenchTargetCount> targets_{};
    IRPrefab::Fog::LineOfSightView view_;
    bool luaReported_ = false;
    double luaPerCallMicros_ = 0.0;
    double luaCapturedMicros_ = 0.0;
    std::array<bool, kLosBenchTargetCount> luaPerCall_{};
    std::array<bool, kLosBenchTargetCount> luaCaptured_{};
};

struct State {
    AutoCaptureState capture_;
    LuaFogProbeState luaProbe_;
    MovingObserverState movingObserver_;
    PlayerWalkState playerWalk_;
    EdgeState edge_;
    DetachedState detached_;
    MiscState misc_;
    WorldPanState worldPan_;
    DepthSlabState depthSlab_;
    ManySourcesState manySources_;
    ChannelProbeState channel_;
    ExploredDecayState exploredDecay_;
    EntityRevealState entityReveal_;
    BodyProbeState bodyProbe_;
    GhostPolicyState ghostPolicy_;
    CeilingState ceiling_;
    SurfaceProbeState surfaceProbe_;
    ShadowProbeState shadowProbe_;
    OcclusionState occlusion_;
    HoleProbeState holeProbe_;
    LosBenchState losBench_;
};

} // namespace FogDemo

#endif /* FOG_DEMO_FOG_DEMO_STATE_H */
