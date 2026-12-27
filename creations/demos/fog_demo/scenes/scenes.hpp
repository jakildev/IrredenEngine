#ifndef FOG_DEMO_SCENES_SCENES_H
#define FOG_DEMO_SCENES_SCENES_H

#include "../fog_demo_state.hpp"

#include <irreden/ir_entity.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_render.hpp>

#include <irreden/voxel/components/component_shape_descriptor.hpp>

#include <span>
#include <string>
#include <vector>

// SDF shape builders the scene units share.
IREntity::EntityId createShape(
    IRMath::vec3 position, IRRender::ShapeType type, IRMath::vec4 params, IRMath::Color color
);
IREntity::EntityId createFieldShape(
    IRMath::vec3 position, IRRender::ShapeType type, IRMath::vec4 params, IRMath::Color color
);

namespace FogDemo {

constexpr IRMath::Color kFogDebugUnexploredColor{255, 0, 255, 255};
// The non-cardinal yaw that renders the paint scenes through the per-axis route.
constexpr float kEdgeZCostCeilingPaintYaw = 0.35f;
// A texel darker than this before fog contributes no ratio: the divisor is
// noise there.
constexpr float kBodyProbeMinLuminance = 8.0f;
constexpr float kFogRimFadeCells = 8.0f;
// The observer height and penalty-free band of the --edge-zcost family.
constexpr float kEdgeZCostObserverZ = 4.5f; // ~floor level (iso +Z is downward)
constexpr float kEdgeZCostCeilingFreeBand = 8.0f;
constexpr float kOcclusionRadius = 12.0f;
constexpr float kOcclusionGroundZ = 4.5f;
constexpr float kOcclusionEyeHeight = 1.5f;
constexpr IRMath::vec2 kOcclusionGroundObserver{-6.0f, 0.0f};
// Both observers stand the same eye height above their drawn surface planes.
constexpr IRMath::vec3 kOcclusionRidgeObserver{0.0f, 0.0f, -0.5f};
constexpr IRMath::vec3 kOcclusionRidgeCenter{0.0f, 0.0f, 1.0f};
constexpr IRMath::ivec3 kOcclusionRidgeSize{2, 16, 4};
constexpr IRMath::vec3 kOcclusionBlockerCenter{0.5f, 0.5f, 1.5f};
constexpr IRMath::vec4 kOcclusionBlockerSize{2.0f, 16.0f, 4.0f, 0.0f};
constexpr IRMath::ivec3 kOcclusionLongWallSize{2, 30, 4};
constexpr float kOcclusionTwoSourcesRadius = 10.0f;
constexpr IRMath::vec2 kOcclusionSourceA{-6.0f, -6.0f};
constexpr IRMath::vec2 kOcclusionSourceB{7.0f, 6.0f};
constexpr IRMath::Color kOcclusionRidgeColor{200, 170, 120, 255};
constexpr IRMath::Color kOcclusionBlockerColor{200, 120, 220, 255};
constexpr IRMath::ivec3 kColumnTopPlateauSize{6, 6, 9};
// At yaw zero, the visible X_NEG and Y_NEG walls lie on these lower corners.
constexpr IRMath::vec2 kColumnTopPlateauMin{-3.0f, -3.0f};
constexpr IRMath::vec2 kColumnTopControlMin{-15.0f, 1.0f};
constexpr float kColumnTopGroundPlaneZ = 4.0f;
constexpr float kColumnTopTopPlaneZ =
    kColumnTopGroundPlaneZ - static_cast<float>(kColumnTopPlateauSize.z);
constexpr float kColumnTopEdge = 1.0f;
constexpr IRMath::vec2 kColumnTopTopObserver{0.0f, 0.0f};
constexpr float kColumnTopTopRadius = 6.0f;
constexpr IRMath::vec2 kColumnTopFootObserver{-8.0f, -8.0f};
constexpr float kColumnTopFootRadius = 20.0f;
constexpr float kColumnTopFootCeiling = 4.0f;
constexpr IRMath::Color kColumnTopPlateauColor{225, 180, 95, 255};
constexpr IRMath::Color kColumnTopControlColor{120, 200, 215, 255};
// Retaining at least one voxel per column keeps treated cut heights aligned.
constexpr float kRevealTreatmentDensity = 0.5f;
constexpr float kRevealTreatmentTone = 0.5f;

extern const IRVideo::AutoScreenshotShot kOcclusionGroundShots[1];
extern const IRVideo::AutoScreenshotShot kOcclusionHighGroundShots[1];
extern const IRVideo::AutoScreenshotShot kOcclusionBlockerShots[1];
extern const IRVideo::AutoScreenshotShot kOcclusionBlockerInertShots[1];
extern const IRVideo::AutoScreenshotShot kOcclusionTwoSourcesShots[1];
extern const IRVideo::AutoScreenshotShot kOcclusionFlatShots[1];
extern const IRVideo::AutoScreenshotShot kOcclusionGroundLosOffShots[1];
extern const IRVideo::AutoScreenshotShot kOcclusionHighGroundSoftShots[1];
extern const IRVideo::AutoScreenshotShot kOcclusionColumnTopShots[2];

OcclusionScene parseOcclusionScene(const std::string &name);
IRMath::vec3 occlusionGroundEye();
// Logs "<tag> FAIL: <message>" and exits non-zero unless @p condition holds.
void requireFogProbe(const char *tag, bool condition, const char *message);
void requireSurfaceProbe(bool condition, const char *message);
bool colorNear(IRMath::Color color, IRMath::vec3 expected, float tolerance);
bool colorMatches(IRMath::Color color, IRMath::vec3 expected);
bool colorEquals(IRMath::Color a, IRMath::Color b);
bool carrierIsEntity(IRMath::uvec2 carrier, IREntity::EntityId entity);
bool matchesFogDebugColor(IRMath::Color color);
void tallyEntityTexels(
    const std::vector<IREntity::EntityId> &ids,
    const std::vector<IRMath::Color> &colors,
    std::span<const IREntity::EntityId> entities,
    int &texels,
    int &unexplored
);
void countEntityTexels(std::span<const IREntity::EntityId> entities, int &texels, int &unexplored);
float luminanceOf(IRMath::Color color);
int rasterScale(const IRRender::FrameDataVoxelToCanvas &frameData);
IRMath::vec3 canvasTexelToWorld(
    IRMath::ivec2 texel, int encoded, const IRRender::FrameDataVoxelToCanvas &frameData
);
IRMath::vec3
predictFieldColor(float state, IRMath::vec3 source, IRMath::vec3 unexplored, float hardDistPastRim);
void probeOcclusionLineOfSight(State &state);
void driveOcclusionHoleControl(State &state);
void snapshotOcclusionHoleBefore(State &state);
void probeOcclusionHoles(State &state, int shotIndex);
void probeOcclusionSurface(State &state);
void probeColumnTop(State &state);
void initOcclusionScene(State &state);

IREntity::EntityId createEdgeGroundSlab(IRMath::ivec2 footprint = {60, 60});
// Builds the scene the parsed flags select and configures its sun and fog.
void initSceneEntities(State &demo);

// Runs at the render front; logs FOG-PAINT-PROBE for the central pillar.
void probeCeilingPillarPaint(State &demo);
// Runs at the render front; logs FOG-PERAXIS-PROBE once at the paint yaw.
void probePerAxisPaint(State &demo);

// --explored-decay, --ghost-policy and --entity-reveal: scenes and probes.
struct C_GhostPolicyMover {};
struct C_GhostPolicyElbow {};
constexpr float kGhostPolicyHiddenObserverX = -80.0f;
constexpr float kEntityRevealRadius = 20.0f;
constexpr float kEntityRevealSoftEdge = 4.0f;
constexpr float kEntityRevealSpacing = 5.0f;
constexpr int kEntityRevealBodyHeight = 16;
constexpr int kEntityRevealDropColumnHeight = 6;

extern const IRVideo::AutoScreenshotShot kExploredDecayShots[5];
extern const IRVideo::AutoScreenshotShot kGhostPolicyShots[3];
extern const IRVideo::AutoScreenshotShot kEntityRevealShots[1];
extern const IRVideo::AutoScreenshotShot kEntityRevealSoftShots[1];

// Runs at the render front; sets the fog's simulation clock for the frame.
void driveExploredDecayClock(State &demo);
void initExploredDecayScene(State &demo);
// Logs FOG-EXPLORED-DECAY for the captured shot and advances the clock.
void probeExploredDecay(State &demo, int shotIndex);
// Logs FOG-GHOST-PROBE; the second shot re-reveals the remembered spot.
void probeGhostPolicy(State &demo, int shotIndex);

// Runs just ahead of FOG_TO_TRIXEL; the next frame's body probe reads it.
void snapshotBodyProbeBeforeFog(State &demo);
// Runs at the render front; logs FOG-BODY-PROBE once after warmup.
void probeEntityRevealBodies(State &demo);
// Runs at the render front; logs FOG-ID-PROBE once after warmup.
void probeEntityRevealIds(State &demo);

// The visible reveal radius (Euclidean) and the explored memory band sit just
// outside it. `revealRadius` reveals a circle of `kRevealRadius`; the band
// occupies the next `kBandWidth` Euclidean rings so the desaturate+darken
// explored shading appears as a ring immediately bordering the bright circle.
constexpr int kRevealRadius = 18;
constexpr int kBandWidth = 8;

// The default scene's square floor box, and the plane its top is drawn on.
constexpr float kFloorSize = 96.0f;
constexpr float kFloorZ = 5.0f;
constexpr float kFloorThickness = 2.0f;
constexpr float kFloorTopZ = kFloorZ - kFloorThickness * 0.5f;
constexpr float kObserverMarkerZ = 0.0f;

// --player-walk: a "detached player" — an SDF pillar marker —
// walks in a straight line at a SUB-VOXEL per-frame step while its analytic
// vision circle (the observer's radius) tracks its float position. The camera
// is fixed (origin), so across the captured sequence the disc + marker slide
// smoothly to the side, the disc edge advances by fractional-voxel amounts, the
// floor reveals (and re-hides behind the trailing edge), and the flat floor
// tiles in its path resolve as crisp partial CRESCENTS that never snap to the
// cell grid — the property a single still can't show and the voxel-grid
// `revealRadius` path cannot produce.
constexpr IRMath::vec2 kWalkStart{-3.0f, 0.0f};
constexpr IRMath::vec2 kWalkTarget{40.0f, 0.0f};

// --edge-zoom (filled cross-section): a STATIC analytic vision
// circle at the origin with VOXEL objects straddling its boundary, zoomed in so
// the cut edge fills the frame. Validates the cut-face cross-section: a
// boundary-cut voxel object caps with a FILLED interior wall (not a see-through
// hole or black wedge). Two mechanisms compose in VOXEL_TO_TRIXEL_STAGE_1/2:
// columns fully outside the disc are dropped (own-column clip — the hidden
// half), and a revealed boundary voxel emits the interior VERTICAL face toward a
// fog-hidden neighbor column (cut face — caps the revealed half). Cut faces
// show only on CAMERA-VISIBLE cut surfaces, so at cardinal yaw 0 the -X-facing
// cut (the green slab) shows its filled wall while the +X/+Y-facing cuts (the
// pillars) cut on back faces and read as a clean object end. The grid stays
// all-unexplored, so only the disc reveals — the cleanest read of the cut wall
// against the floor edge.
constexpr float kEdgeVisionRadius = 9.0f;

// --edge-sdf-blocker: the SAME --edge-zoom scene (hard-disc vision
// circle + boundary VOXEL objects) PLUS one SDF BOX carrying
// C_LightBlocker{blocksLOS_=true}, standing on the floor and straddling the -Y
// disc arc (an arc the voxel objects leave clear). The fog cut is the
// geometric cap: it is content-independent —
// any surface that rasterizes caps at the disc boundary, so the box's fog-hidden
// -Y half fills with the toned cut wall exactly like the voxel green slab on -X,
// with no light-occlusion-bitfield read. This scene is the permanent enabled-path
// regression gate that a blocksLOS_ SDF straddling the disc still caps (the
// geometric cap does not special-case or exclude blockers). -Y is camera-visible
// at cardinal yaw 0, so the cut face shows directly. The committed zoom5 + zoom9
// refs are the gate.
// The blocker BOX: centered on the -Y disc arc (y == -kEdgeVisionRadius at x=0)
// and standing up off the floor (iso +Z is downward; base ≈ floor top z=5, top
// up-screen). Its near (+Y) half falls inside the disc and renders; its far
// (-Y) half is fog-hidden and is where the cut wall must fill.
constexpr IRMath::vec3 kSdfBlockerCenter{0.0f, -kEdgeVisionRadius, -1.0f};
constexpr IRMath::vec4 kSdfBlockerHalfExtents{4.0f, 5.0f, 6.0f, 0.0f};
constexpr IRMath::Color kSdfBlockerColor{200, 120, 220, 255};

constexpr float kDetachedVisionRadius = 9.0f;
constexpr IRMath::ivec2 kDetachedCanvasSize{200, 200};
constexpr IRMath::ivec3 kDetachedPoolSize{24, 24, 24};
constexpr IRMath::ivec3 kDetachedSolidSize{16, 8, 4};

// --edge-smooth (Mode B): the SAME boundary-straddling voxel scene as
// --edge-zoom, but the vision circle carries a wide edge softness so the reveal
// has a SMOOTH analytic band, not a hard column-quantized edge. A per-voxel
// own-column drop that culls any column with reveal < 0.5 pins the
// object silhouette to the binary radius while the floor fades past it on the
// soft band; the cull drops only FULLY-hidden columns (reveal <= 0) so the
// partially-revealed boundary columns rasterize and FOG_TO_TRIXEL fades the
// object's silhouette + cut wall on the same curve as the floor. Same geometry
// + camera as --edge-zoom so a side-by-side reads the smooth silhouette
// directly.
constexpr float kEdgeSmoothEdge = 3.0f; // world-unit soft-band half-width (≫ the 1-cell lattice)

// --edge-zcost: the vision disc as an XY radius with a Z-COST HEIGHT
// PENALTY. The observer sits at floor level (kEdgeZCostObserverZ); a central
// TALL voxel pillar at the observer's XY has its base at the floor (revealed —
// |z - observerZ| small) and its top far above (penalized past the disc radius
// → faded then dropped), while a LOW cube a few cells over stays fully revealed
// at the same XY band. The pure height readout: matter far from the observer's
// height reveals less even at equal XY distance. The effective reveal distance
// is dist_xy + zCost * |z - observerZ|, evaluated per pixel in FOG_TO_TRIXEL and
// (own-column drop) per voxel in VOXEL_TO_TRIXEL_STAGE_1. Static, straight-down
// sun, all-unexplored grid (only the disc reveals) → deterministic refs. zCost 0
// would render byte-identical to --edge-zoom; the point of this scene is zCost>0.
constexpr float kEdgeZCostRadius = 14.0f;
constexpr float kEdgeZCostFactor = 1.0f; // extra reach per world unit of |z - observerZ|

// --edge-zcost-asym: the same XY-radius vision disc as --edge-zcost,
// generalized to ASYMMETRIC up/down height costs (freeBand 0). A pillar
// standing UP from the observer (top at z ≈ -24, same geometry as the
// --edge-zcost pillar) fades fast under kEdgeZCostAsymUpCost. A SHORT block
// standing DOWN from the observer at a separate X offset stays mostly
// revealed under the much smaller kEdgeZCostAsymDownCost — the asymmetry
// readout, each against its own achievable reach.
//
// The down side is deliberately SHORT, not a mirror of the up pillar's
// length: at this camera pose the render cull's usable reach is NOT
// symmetric in Z — content extending "up" (toward smaller Z / the camera)
// gets generous headroom, but content extending "down" (toward larger Z /
// away from the camera) is culled past roughly 4 world units. Reaching for
// the same ~20-unit magnitude the up pillar uses would silently render as an
// inert stub.
//
// The mechanism is NOT known, and the shadow-feeder sweep is NOT it. That
// inference is tempting — the sweep really does widen the cull only toward
// the sun, which for this scene's straight-up sun is the up side — but it is
// ruled out twice over. (a) Measured: disabling sun shadows zeroes
// `sweepDistance_` (`frameShadowFeederParams`), which returns
// `shadowFeederIsoBounds` to the un-widened viewport and changes nothing else
// about the cull — an isolating variant for the sweep alone — and the up
// pillar still rendered in full. (b) By construction: the sweep widens cull
// ADMISSION, not visibility; stage 2 returns before the colour +
// entity-id taps for any voxel in the widened region (`isShadowFeederIso`,
// c_voxel_to_trixel_stage_2_body.glsl, on this scene's yaw-0 path), so a
// feeder is never displayed and the widening cannot lengthen on-screen
// geometry. The open question is unresolved — treat it as unanswered.
//
// `kEdgeZCostAsymDownXOffset` sits close enough to the disc
// radius that the small achievable |Δz| still produces a measurable reveal
// delta between the shipped low cost and a mirrored (zCostUp-equal) cost.
constexpr float kEdgeZCostAsymUpCost = 1.0f;
constexpr float kEdgeZCostAsymDownCost = 0.25f;
constexpr float kEdgeZCostAsymFreeBand = 0.0f;
// X offset for the up pillar (mirrored to -this) — comfortably inside the
// radius-14 disc, matching --edge-zcost's own pillar distance budget.
constexpr float kEdgeZCostAsymUpXOffset = 6.0f;
// X offset for the down block — deliberately closer to the radius than the
// up pillar's offset (see the scene comment above): the achievable |Δz| on
// the down side is small, so distXY needs to already consume most of the
// radius budget for a modest cost difference to cross the reveal boundary.
constexpr float kEdgeZCostAsymDownXOffset = 12.0f;

// --edge-zcost-ceiling: the same XY-radius vision disc and pillar
// geometry as --edge-zcost, but with a penalty-free BAND around the observer's
// height (freeBand) and a near-radius zCostUp so the reveal collapses within
// ~1 unit past the band — a hard ceiling instead of a linear fade. Matter
// within freeBand units above the observer reads fully revealed; past it, the
// pillar cuts off sharply.
// >= radius per unit so the reveal collapses within ~1 unit past the band —
// the "hard ceiling" readout rather than a linear fade.
constexpr float kEdgeZCostCeilingUpCost = kEdgeZCostRadius;

extern const IRVideo::AutoScreenshotShot kShots[3];
extern const IRVideo::AutoScreenshotShot kWalkShots[6];
extern const IRVideo::AutoScreenshotShot kEdgeShots[3];
extern const IRVideo::AutoScreenshotShot kEdgeSdfBlockerShots[2];
extern const IRVideo::AutoScreenshotShot kDetachedEdgeShots[3];
extern const IRVideo::AutoScreenshotShot kDetachedBodyShots[1];
extern const IRVideo::AutoScreenshotShot kDetachedBodySoftShots[1];
extern const IRVideo::AutoScreenshotShot kDetachedBodyHiddenShots[1];
extern const IRVideo::AutoScreenshotShot kDetachedBodyNoSolidShots[1];
extern const IRVideo::AutoScreenshotShot kDetachedExemptShots[1];
extern const IRVideo::AutoScreenshotShot kDetachedFieldHiddenShots[1];
extern const IRVideo::AutoScreenshotShot kEdgeSmoothShots[3];
extern const IRVideo::AutoScreenshotShot kEdgeZCostShots[2];
extern const IRVideo::AutoScreenshotShot kEdgeZCostAsymShots[2];
extern const IRVideo::AutoScreenshotShot kEdgeZCostCeilingShots[2];
extern const IRVideo::AutoScreenshotShot kEdgeZCostCeilingPaintShots[3];
extern const IRVideo::AutoScreenshotShot kPerAxisOverflowShots[1];
extern const IRVideo::AutoScreenshotShot kLightingDensityShots[3];
extern const IRVideo::AutoScreenshotShot kWorldPanShots[4];
extern const IRVideo::AutoScreenshotShot kDepthSlabShots[2];
extern const IRVideo::AutoScreenshotShot kManySourcesShots[1];
extern const IRVideo::AutoScreenshotShot kChannelProbeShots[1];

// Places the marker at @p position with its target there, so it stands still.
void spawnObserver(State &demo, IRMath::vec2 position);
// Moves the marker one step toward its target and its vision circle with it.
void stepObserver(State &demo);
// Runs at the render front; steps a sent observer and remembers what it sees.
void driveObserver(State &demo);
// Sends the observer to the ground under the pointer. The first call replaces
// the authored reveal with explored ground and spawns the marker.
void sendObserver(State &demo);
void registerObserverControls(State &demo);
void drivePlayerWalk(State &demo);
void probeDetachedCanvas(const State &demo);
void probeLuaFogUpload(State &demo);
void probeLightingDensity(const State &demo, int shotIndex);
void initWorldPanScene(State &demo);
void probeWorldPan(const State &demo, int shotIndex);
void initDepthSlabScene(State &demo);
void driveDepthSlab(State &demo);
void probeDepthSlab(const State &demo, int shotIndex);
void initManySourcesScene(State &demo);
void probeManySources(const State &demo);
void initChannelProbeScene(State &demo);
void probeChannel(const State &demo);
double losBenchMicros();
void runLosQueryBench(State &demo);

} // namespace FogDemo

#endif /* FOG_DEMO_SCENES_SCENES_H */
