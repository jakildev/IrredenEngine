#include "canvas_stress_spawners.hpp"

#include <irreden/ir_engine.hpp>
#include <irreden/ir_entity.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/math/sdf.hpp>

#include <irreden/common/components/component_auto_spin.hpp>
#include <irreden/common/components/component_rotation_mode.hpp>
#include <irreden/entity/components/component_local_transform.hpp>
#include <irreden/input/components/component_hitbox_2d.hpp>
#include <irreden/render/canvas_part.hpp>
#include <irreden/render/components/component_entity_canvas.hpp>
#include <irreden/render/entity_canvas.hpp>
#include <irreden/update/components/component_angular_velocity.hpp>
#include <irreden/voxel/components/component_shape_descriptor.hpp>
#include <irreden/voxel/components/component_voxel_set.hpp>

#include <cstdint>
#include <string>
#include <vector>

namespace CanvasStress {

using namespace IRComponents;
using namespace IREntity;
using namespace IRMath;

namespace {

// Detached RE-VOXELIZE test solids. Distinct from the
// forward-scatter DETACHED cubes: these rotate by re-filling their
// private pool at the full-rotation CELL positions (the rotation lives in the
// cells, not a 2D deform), so an asymmetric solid reads as a true 3D-rotated
// solid. Canvas + pool are larger than the forward-scatter cubes because a
// re-voxelized solid spans its FULL rotated AABB (≈ base extent × √3), not the
// static footprint.
// Canvas sized like the forward-scatter cubes (so the composite shows them at a
// comparable scale, not shrunk) but with headroom for the rotated AABB; the pool
// 3D bounds span that AABB (base extent × √3). A denser base box keeps the
// round-to-cell surface readable.
constexpr ivec2 kReVoxCanvasSize{140, 140};
constexpr ivec3 kReVoxPoolSize{22, 22, 22};

// Screen-horizontal pair: world (-s, +s, 0) / (+s, -s, 0) spread along iso.x.
constexpr float kImpulseHalfSpacing = 18.0f;
constexpr vec3 kImpulseDetachedAxis{0.4f, 1.0f, 0.6f};
constexpr vec3 kImpulseGridAxis{0.3f, 0.2f, 1.0f};

// Color a re-voxelize verification voxel by its model position so a stale
// exposed-mask defect reads as a color break (a wrong / buried face) or
// a black gap (a hole) instead of being hidden by a uniform fill. Each model
// axis drives one RGB channel, so every visible face shows a distinct gradient.
Color reVoxelizeVerifyColor(vec3 modelPos, ivec3 size) {
    const vec3 half = vec3(size) * 0.5f;
    auto chan = [](float v, float ext) -> std::uint8_t {
        const float t = IRMath::clamp((v + ext) / IRMath::max(2.0f * ext, 1.0f), 0.0f, 1.0f);
        return static_cast<std::uint8_t>(40.0f + 200.0f * t);
    };
    return Color{chan(modelPos.x, half.x), chan(modelPos.y, half.y), chan(modelPos.z, half.z), 255};
}

// Two SDF box markers on a focused voxel canvas (--focus-mixed-shape):
// world entities separated along +x with a two-cell gap, so the
// shape pass's owner-relative placement is measured against the world
// positions the composite puts the canvas at.
void spawnMixedShapeMarkers(EntityId canvasEntity) {
    const IRArgs::Parser &args = IREngine::args();
    vec3 first{3.0f, 0.0f, 0.0f};
    if (args.wasProvided("--mixed-shape-at")) {
        const std::vector<float> &at = args.getFloats("--mixed-shape-at");
        first = vec3(at[0], at[1], at[2]);
    }
    const float size = static_cast<float>(IRMath::max(args.getInt("--mixed-shape-size"), 1));
    C_ShapeDescriptor marker{IRRender::ShapeType::BOX, vec4(size), Color{240, 180, 40, 255}};
    if (args.getFlag("--mixed-shape-hollow")) {
        marker.flags_ |= IRMath::SDF::SHAPE_FLAG_HOLLOW;
    }
    if (args.getFlag("--mixed-shape-depth-color")) {
        marker.flags_ |= IRMath::SDF::SHAPE_FLAG_DEPTH_COLOR;
    }
    marker.canvasEntity_ = canvasEntity;
    IREntity::createEntity(C_LocalTransform{first}, marker);
    IREntity::createEntity(C_LocalTransform{first + vec3(size + 2.0f, 0.0f, 0.0f)}, marker);
}

// Carve `shape` out of a centered-around-origin voxel set by deactivating the
// voxels outside the silhouette, then resync the active mask + face-occlusion.
void carveOrbitShape(C_VoxelSetNew &vs, OrbitShape shape) {
    const vec3 half = vec3(vs.size_) * 0.5f;
    const float r = IRMath::min(half.x, IRMath::min(half.y, half.z));
    vs.carve([&](vec3 p) {
        const float ax = IRMath::abs(p.x);
        const float ay = IRMath::abs(p.y);
        const float az = IRMath::abs(p.z);
        bool keep = true;
        switch (shape) {
        case OrbitShape::SPHERE:
            keep = IRMath::length(p) <= r;
            break;
        case OrbitShape::OCTAHEDRON:
            keep = (ax + ay + az) <= r * 1.35f;
            break;
        case OrbitShape::PYRAMID: {
            // 0 base .. 1 apex. World +z points DOWN on screen (see
            // engine/math/CLAUDE.md), so the apex must sit at -z to read
            // apex-up: this shape is the orbit ring's z-asymmetry canary —
            // authored apex-at-+z it rendered upside-down and masqueraded as a
            // detached-canvas inversion bug.
            const float t = (half.z - p.z) / IRMath::max(2.0f * half.z, 1.0f);
            const float span = r * (1.0f - IRMath::clamp(t, 0.0f, 1.0f));
            keep = ax <= span && ay <= span;
            break;
        }
        case OrbitShape::CROSS: {
            const float arm = r * 0.52f; // thicker bars read cleanly under spin

            const int onAxis = static_cast<int>(ax <= arm) + static_cast<int>(ay <= arm) +
                               static_cast<int>(az <= arm);
            keep = onAxis >= 2; // near 2+ axes -> the three bars of a 3D plus
            break;
        }
        case OrbitShape::FRAME: {
            constexpr float edge = 1.5f;
            const int onEdge = static_cast<int>(ax >= half.x - edge) +
                               static_cast<int>(ay >= half.y - edge) +
                               static_cast<int>(az >= half.z - edge);
            keep = onEdge >= 2; // near 2+ faces -> the 12 cube edges (wireframe)
            break;
        }
        case OrbitShape::CUBE:
        default:
            keep = true;
            break;
        }
        return !keep;
    });
}

// ── Composite entities ──────────────────────────────────────────────
// One detached canvas hosting several voxel sets, each posed by its own
// transform (C_CanvasPart → PROPAGATE_CANVAS_PARTS → one cell group per part in
// the host's pool). Three opt-in groups share the fixtures below:
// `sharedparts` is the render regression and the revox-face twin, `detach`
// walks parts out of their host, `residency` treats entity canvases as a
// budgeted resource across a pan.

constexpr ivec2 kSharedCanvasSize{256, 256};
// Extent the parts move through, not their voxel count: x/y span the spread
// plus a rotated solid, z only a rotated solid.
constexpr ivec3 kSharedPoolSize{88, 88, 24};
// World step between neighbouring parts along the screen-horizontal (-x, +y):
// 64 iso units, so at the revox-face metric's zoom 8 (80 iso units across)
// only the focused part is on screen.
constexpr float kSharedPartStep = 32.0f;
static_assert(
    kSharedPartStep + static_cast<float>(kReVoxSolidSize.x) <=
        0.5f * static_cast<float>(kSharedPoolSize.x),
    "The outer parts, at any rotation, must stay inside the shared pool extent"
);
static_assert(
    3 * kReVoxSolidSize.x * kReVoxSolidSize.x <= kSharedPoolSize.z * kSharedPoolSize.z,
    "A rotated proof solid must fit the shared pool's depth"
);

struct SharedPartFixture {
    vec3 offset_;
    vec3 rotationAxis_;
    float rotationAngle_;
    vec3 spinAxis_;
    float spinRateScale_;
    Color color_;
    bool carve_;
};

// Pose and carve of each part match the `lprism`, `cube` and `grounded`
// fixtures of scripts/render_revox_lattice.py, in that order, so
// render-revox-face-metric.py gates a hosted part with the oracle of its
// single-canvas twin. Distinct spin rates: the parts visibly de-sync.
constexpr int kSharedPartCount = 3;
constexpr SharedPartFixture kSharedParts[kSharedPartCount]{
    {{kSharedPartStep, -kSharedPartStep, 0.0f},
     {1.0f, 0.6f, 0.3f},
     IRMath::kPi / 4.5f,
     {1.0f, 1.0f, 0.4f},
     1.0f,
     {255, 150, 60, 255},
     true},
    {{0.0f, 0.0f, 0.0f},
     {0.3f, 1.0f, 0.5f},
     IRMath::kPi / 5.0f,
     {0.4f, 1.0f, 0.6f},
     1.7f,
     {70, 210, 210, 255},
     false},
    {{-kSharedPartStep, kSharedPartStep, 0.0f},
     {0.5f, 1.0f, 0.2f},
     IRMath::kPi / 4.2f,
     {0.7f, 0.3f, 1.0f},
     2.6f,
     {210, 120, 255, 255},
     false},
};

CompositeHost spawnCompositeHost(
    CanvasStressState &state, const std::string &name, const C_LocalTransform &local, float yawRate
) {
    C_EntityCanvas canvas = IRPrefab::EntityCanvas::createWithVoxelPool(
        name,
        kSharedCanvasSize,
        kSharedPoolSize,
        state.settings_.screenLockDetached_
    );
    const EntityId host = IREntity::createEntity(
        local,
        C_RotationMode{RotationMode::DETACHED_REVOXELIZE},
        C_AutoSpin{vec3(0.0f, 0.0f, 1.0f), yawRate},
        canvas
    );
    return {host, canvas.canvasEntity_};
}

EntityId spawnCanvasPart(
    EntityId host,
    const C_LocalTransform &local,
    ivec3 size,
    Color color,
    vec3 spinAxis,
    float spinRate
) {
    const EntityId part = IRPrefab::CanvasPart::create(host, local, size, color);
    IREntity::setComponent(part, C_AutoSpin{spinAxis, spinRate});
    return part;
}

// Phase-0 measurement fixture (`--parts-count N`): N spinning cubes on a ring,
// hosted in ONE canvas, or — with `--separate-canvases` — each on a canvas of
// its own, the shape a composite had before parts could share one. Same
// solids, same poses, same spin; `--auto-profile` reports the difference.
void spawnPartsBench(CanvasStressState &state, int count, bool separateCanvases, float spin) {
    constexpr ivec3 kBenchCube{8, 8, 8};
    constexpr float kBenchRadius = 30.0f;
    constexpr vec3 kBenchAxes[]{
        {0.0f, 0.0f, 1.0f},
        {1.0f, 0.0f, 0.0f},
        {0.0f, 1.0f, 0.0f},
        {1.0f, 1.0f, 1.0f},
    };
    CompositeHost host{};
    if (!separateCanvases) {
        host = spawnCompositeHost(state, "parts_bench", C_LocalTransform{vec3(0.0f)}, 0.0f);
    }
    for (int i = 0; i < count; ++i) {
        const float angle = IRMath::kTwoPi * static_cast<float>(i) / static_cast<float>(count);
        // Whole cells: every cube resamples onto the same lattice either way.
        const vec3 world = vec3(
            IRMath::roundVec3HalfUp(
                vec3(kBenchRadius * IRMath::cos(angle), kBenchRadius * IRMath::sin(angle), 0.0f)
            )
        );
        const vec3 axis = kBenchAxes[i % 4];
        const vec4 rotation = IRMath::quatAxisAngle(IRMath::normalize(axis), IRMath::kQuarterPi);
        const float rate = spin * (1.0f + 0.25f * static_cast<float>(i % 4));
        const Color color = compositePaletteColor(i);
        if (!separateCanvases) {
            spawnCanvasPart(
                host.entity_,
                C_LocalTransform{world, rotation},
                kBenchCube,
                color,
                axis,
                rate
            );
            continue;
        }
        C_EntityCanvas canvas = IRPrefab::EntityCanvas::createWithVoxelPool(
            "parts_bench_" + std::to_string(i),
            ivec2(64, 64),
            ivec3(14, 14, 14),
            state.settings_.screenLockDetached_
        );
        IREntity::createEntity(
            C_LocalTransform{vec3(0.0f)},
            C_VoxelSetNew{kBenchCube, color, true, canvas.canvasEntity_}
        );
        IREntity::createEntity(
            C_LocalTransform{world, rotation},
            C_RotationMode{RotationMode::DETACHED_REVOXELIZE},
            C_AutoSpin{axis, rate},
            canvas
        );
    }
    IR_LOG_INFO(
        "canvas_stress: parts bench — {} cubes on {}",
        count,
        separateCanvases ? "separate canvases" : "one shared canvas"
    );
}

} // namespace

// One detached SO(3) CANARY cube: a per-entity canvas (textures
// + voxel pool), a voxel cube allocated into that pool, and a world entity
// carrying C_EntityCanvas + RotationMode::DETACHED_REVOXELIZE that
// ENTITY_CANVAS_TO_FRAMEBUFFER composites. Rides re-voxelize — the sole shipped
// detached SO(3) renderer, where SYSTEM_REBUILD_DETACHED_VOXELS re-fills
// the private pool at the full rotation's cell positions each frame — not plain
// DETACHED's single-canvas faceDeformationMatrixSO3 deform, which degrades
// off-snap. Re-voxelize reads cleanly at every pose.

EntityId spawnDetachedVoxelObject(
    CanvasStressState &state, int index, vec3 worldPos, vec3 spinAxis, float spinRate, Color color
) {
    // The pool MUST span the cube's ROTATED AABB or the rotated cells clip at the
    // pool bound: a 10³ cube reaches 5√3 ≈ 8.66 cells from the centered pool
    // origin under rotation, so a 20³ pool (half-extent 10) clears it with margin
    // — the same base×√3 rule kReVoxPoolSize follows for the 12³ proof solids.
    constexpr ivec2 kCanvasSize{128, 128};
    constexpr ivec3 kPoolSize{20, 20, 20};
    constexpr ivec3 kCubeSize{10, 10, 10};

    // World lighting (AO + directional sun + sky, and — when world-placed —
    // world sun-shadow + light-volume RECEIVE) is attached by
    // createWithVoxelPool by default whenever the canvas isn't
    // screen-locked.
    C_EntityCanvas canvas = IRPrefab::EntityCanvas::createWithVoxelPool(
        "detached_canvas_" + std::to_string(index),
        kCanvasSize,
        kPoolSize,
        state.settings_.screenLockDetached_
    );
    // Foreground-depth acceptance: the floating canary cubes carry FOREGROUND depth
    // priority so they render fully in front of the SDF floor at every zoom and
    // yaw (the `--only canary,floor` case) instead of clipping behind it as world
    // iso-depth grows. No-op under screenLocked_ (the composite gates priority on
    // !screenLocked_), so the screen-locked byte-identical regression canary is
    // unchanged. The canary still writes depth, so --depth-probe-assert 321,511
    // reads inside the foreground near band and PASSes.
    canvas.depthPriority_ = 1;

    // The voxel cube lives centered in the detached canvas's pool so
    // SYSTEM_REBUILD_DETACHED_VOXELS rotates its cells about the pool origin
    // (translation-free) and keeps the cube centered on its canvas as it tumbles.
    IREntity::createEntity(
        C_LocalTransform{vec3(0.0f)},
        C_VoxelSetNew{kCubeSize, color, true, canvas.canvasEntity_}
    );

    // The world entity carries the canvas wrapper + re-voxelize rotation mode +
    // continuous spin. AUTO_SPIN_LOCAL_TRANSFORM advances C_LocalTransform's SO(3)
    // quaternion each UPDATE tick; PROPAGATE_CANVAS_ROTATION threads it onto the
    // canvas, and REBUILD_DETACHED_VOXELS re-rasterizes the cells at that rotation.
    return IREntity::createEntity(
        C_LocalTransform{worldPos},
        C_RotationMode{RotationMode::DETACHED_REVOXELIZE},
        C_AutoSpin{spinAxis, spinRate},
        C_HitBox2D{},
        canvas
    );
}

// One detached RE-VOXELIZE proof solid. Same canvas + private-pool shape
// as the canary cubes above (also RotationMode::DETACHED_REVOXELIZE),
// but carries the carve / multi-color verification machinery: RotationMode::DETACHED_REVOXELIZE
// routes it through the GPU scatter (cells re-filled at the full rotation) + the
// cardinal raster path. When `carveAsymmetric`, an +x/+y quadrant column is
// carved out of the centered box to make an L-prism — the asymmetric solid whose
// true-3D rotation a 2D forward-scatter skew cannot represent (the headline
// discriminator). When `multiColor`, each voxel is tinted by its model
// position — the verification vehicle: a dense uniform solid hides the
// stale exposed-mask defect (the distance buffer fills gated holes, uniform color
// masks wrong faces), so the discriminating solid must be multi-color (and the
// carve makes it sparse/concave so rotation changes which faces are exposed).
// `initialRotation` seeds a clear off-cardinal pose so even shot 0 reads as true-3D.
// Returns the world entity (the one carrying the canvas and the rotation).
EntityId spawnDetachedReVoxelizeSolid(
    int index,
    vec3 worldPos,
    vec4 initialRotation,
    vec3 spinAxis,
    float spinRate,
    Color color,
    bool carveAsymmetric,
    bool multiColor,
    bool screenLocked,
    ivec3 solidSize
) {
    // World-depth compositing is the engine default; `screenLocked`
    // (--screen-lock-detached / --solo-revox) reverts this solid to the
    // fixed-depth overlay regression path — createWithVoxelPool skips the
    // lighting-archetype pair for a screen-locked canvas.
    C_EntityCanvas canvas = IRPrefab::EntityCanvas::createWithVoxelPool(
        "revox_canvas_" + std::to_string(index),
        kReVoxCanvasSize,
        kReVoxPoolSize,
        screenLocked
    );

    // Centered around origin so SYSTEM_REBUILD_DETACHED_VOXELS can rotate the
    // cells about the pool origin (translation-free) and keep the solid centered
    // on its canvas as it tumbles.
    EntityId solid = IREntity::createEntity(
        C_LocalTransform{vec3(0.0f)},
        C_VoxelSetNew{solidSize, color, true, canvas.canvasEntity_}
    );
    if (IREngine::args().getInt("--focus-revox") == index &&
        IREngine::args().getFlag("--focus-mixed-shape")) {
        spawnMixedShapeMarkers(canvas.canvasEntity_);
    }

    if (carveAsymmetric) {
        C_VoxelSetNew &voxelSet = IREntity::getComponent<C_VoxelSetNew>(solid);
        voxelSet.carve([](vec3 pos) { return pos.x > 0.0f && pos.y > 0.0f; });
    }

    if (multiColor) {
        C_VoxelSetNew &voxelSet = IREntity::getComponent<C_VoxelSetNew>(solid);
        for (int i = 0; i < voxelSet.numVoxels_; ++i) {
            if (voxelSet.voxels()[i].color_.alpha_ == 0) {
                continue; // skip carved-away voxels
            }
            voxelSet.voxels()[i].color_ =
                reVoxelizeVerifyColor(voxelSet.positions()[i].pos_, voxelSet.size_);
        }
        // RGBA written through the raw pool span (no alpha change) — the active
        // mask is unaffected; the notification queues the record upload.
        voxelSet.markPoolRecordsChanged();
    }

    return IREntity::createEntity(
        C_LocalTransform{worldPos, initialRotation},
        C_RotationMode{RotationMode::DETACHED_REVOXELIZE},
        C_AutoSpin{spinAxis, spinRate},
        canvas
    );
}

// Spawn one orbit-ring shape at `worldPos`, carved to `shape`, spinning about
// `spinAxis` at `spinRate`. `mode` selects the render path: GRID rasterizes into
// the shared world pool; DETACHED / DETACHED_REVOXELIZE each get a private canvas
// + pool composited by ENTITY_CANVAS_TO_FRAMEBUFFER.
void spawnOrbitShape(
    CanvasStressState &state,
    int index,
    vec3 worldPos,
    OrbitShape shape,
    RotationMode mode,
    int extent,
    vec3 spinAxis,
    float spinRate,
    vec4 initialRotation,
    Color color
) {
    const bool focused = IREngine::args().getInt("--focus-orbit") == index;
    const int sourceExtent =
        focused && IREngine::args().getFlag("--focus-single-voxel") ? 1 : extent;
    const bool adjacent = focused && IREngine::args().getFlag("--focus-adjacent-voxels");
    const ivec3 shapeSize = adjacent ? ivec3(2, 1, 1) : ivec3(sourceExtent);

    if (mode == RotationMode::GRID) {
        // An exact-fit extent x 1 x extent plate allocates only its authored
        // cells, unlike a plate carved from the full box: rotated in plane it
        // covers more exposed destination cells than it has slots.
        const bool exactFitPlate = focused && IREngine::args().getFlag("--focus-exact-fit-plate");
        const EntityId e = IREntity::createEntity(
            C_LocalTransform{worldPos, initialRotation},
            C_RotationMode{RotationMode::GRID},
            C_AutoSpin{spinAxis, spinRate},
            C_VoxelSetNew{
                exactFitPlate ? ivec3(sourceExtent, 1, sourceExtent) : shapeSize,
                color,
                true
            }
        );
        if (!exactFitPlate) {
            carveOrbitShape(IREntity::getComponent<C_VoxelSetNew>(e), shape);
        }
        if (focused) {
            state.settings_.gridCapacitySet_ = e;
        }
        return;
    }
    // Detached: private canvas + pool scale with the shape so large and small
    // orbiters composite at proportional on-screen size. The pool spans the
    // rotated AABB (extent x sqrt(3)); the canvas footprint (≈ 12 px/voxel, like
    // the forward-scatter cubes) sets the composite scale.
    const int poolDim = static_cast<int>(IRMath::ceil(static_cast<float>(extent) * 1.85f));
    const int padding = focused && IREngine::args().getFlag("--focus-alternate-parity") ? 2 : 0;
    const int requestedScale = focused ? IREngine::args().getInt("--focus-canvas-scale") : 1;
    const int canvasScale = IRMath::clamp(requestedScale, 1, 4);
    if (canvasScale != requestedScale) {
        IR_LOG_WARN("focus-canvas-scale clamped to {} (valid range 1-4)", canvasScale);
    }
    const ivec2 canvasSize{extent * 12 * canvasScale + padding, extent * 12 * canvasScale};
    const ivec3 poolSize{poolDim, poolDim, poolDim};
    C_EntityCanvas canvas = IRPrefab::EntityCanvas::createWithVoxelPool(
        "orbit_canvas_" + std::to_string(index),
        canvasSize,
        poolSize,
        state.settings_.screenLockDetached_
    );
    const EntityId solid = IREntity::createEntity(
        C_LocalTransform{vec3(0.0f)},
        C_VoxelSetNew{shapeSize, color, true, canvas.canvasEntity_}
    );
    if (!adjacent) {
        carveOrbitShape(IREntity::getComponent<C_VoxelSetNew>(solid), shape);
    }
    if (focused && IREngine::args().getFlag("--focus-coincident-voxel")) {
        IREntity::createEntity(
            C_LocalTransform{vec3(0.0f)},
            C_VoxelSetNew{ivec3(1), Color{255, 64, 32, 255}, true, canvas.canvasEntity_}
        );
    }
    if (focused && IREngine::args().getFlag("--focus-mixed-shape")) {
        spawnMixedShapeMarkers(canvas.canvasEntity_);
    }
    IREntity::createEntity(
        C_LocalTransform{worldPos, initialRotation},
        C_RotationMode{mode},
        C_AutoSpin{spinAxis, spinRate},
        canvas
    );
}

void spawnPriorityDetachedUnit(CanvasStressState &state, const PriorityUnitSpec &spec) {
    constexpr ivec2 kCanvasSize{128, 128};
    constexpr ivec3 kPoolSize{20, 20, 20};
    constexpr ivec3 kCubeSize{10, 10, 10};
    C_EntityCanvas canvas = IRPrefab::EntityCanvas::createWithVoxelPool(
        spec.canvasPrefix_ + std::to_string(spec.index_),
        kCanvasSize,
        kPoolSize
    ); // world-placed (screenLocked=false default) ⇒ participates in shared depth
    canvas.depthPriority_ = spec.depthPriority_; // per-ENTITY carrier (0 = none)
    const EntityId voxelSet = IREntity::createEntity(
        C_LocalTransform{vec3(0.0f)},
        C_VoxelSetNew{kCubeSize, spec.color_, true, canvas.canvasEntity_}
    );
    if (spec.voxelPriority_ != 0) {
        IREntity::getComponent<C_VoxelSetNew>(voxelSet).changeVoxelPriorityAll(spec.voxelPriority_);
    }
    if (spec.rotate_) {
        // Non-cardinal axis + a fixed initial angle so the canvas rotation is
        // non-identity even at spin rate 0 (`--no-spin`) — that forces the MODE 1
        // inverse-resample fill deterministically. AutoSpin then accumulates onto
        // the initial pose, so spin-enabled runs tumble it continuously for the
        // visual proof.
        constexpr vec3 kSpinAxis{0.4f, 1.0f, 0.2f};
        const vec4 fixedPose = IRMath::quatAxisAngle(kSpinAxis, 0.6f);
        IREntity::createEntity(
            C_LocalTransform{spec.worldPos_, fixedPose},
            C_RotationMode{RotationMode::DETACHED_REVOXELIZE},
            C_AutoSpin{kSpinAxis, state.settings_.noSpin_ ? 0.0f : kDetachedSpinBaseRadPerFrame},
            canvas
        );
        return;
    }
    IREntity::createEntity(
        C_LocalTransform{spec.worldPos_},
        C_RotationMode{RotationMode::DETACHED_REVOXELIZE},
        canvas
    );
}

// Small/low-zoom repro (`--only smallzoom`). The orbit + canary detached
// canvases are sized TIGHT to their pool's iso footprint at base resolution,
// so subdivisionCap pins cubeSub == 1 and they never exercise the
// gap/oversize class. The real bug needs a canvas sized GENEROUSLY
// relative to its pool, so the footprint cap leaves room for cubeSub > 1 — then
// at low zoom the de-tile gather minifies and the NEAREST iso-brick parity
// reconstruction aliases (see-through gaps) while the cubeSub factor leaks into
// on-screen size. This spawns a small (3³) world-placed DETACHED_REVOXELIZE cube
// on a generous 256² canvas (footprintCap ≫ 1) next to a GRID cube of the SAME
// world extent, so the captures show both the gap fix and the size match against
// GRID. STATIC (no spin) so the before/after is deterministic. World-placed (not
// screen-locked) and at the screen-center column so the detached-canvas cull
// keeps it on-screen at camera (0,0).
void spawnSmallZoomRepro(CanvasStressState &state) {
    constexpr ivec3 kCubeSize{3, 3, 3};
    // Detached subject: generous canvas (256²) over a snug pool (5³) ⇒ the
    // footprint cap leaves room for cubeSub up to ~8 at baseSub 8, so the gap
    // class manifests at low zoom and the zoom-track fix has something to lower.
    constexpr ivec2 kCanvasSize{256, 256};
    constexpr ivec3 kPoolSize{5, 5, 5};
    constexpr vec3 kDetachedPos{0.0f, 0.0f, 0.0f};
    constexpr vec3 kGridPos{-14.0f, -14.0f, 0.0f};
    constexpr Color kColor{90, 210, 235, 255};

    C_EntityCanvas canvas = IRPrefab::EntityCanvas::createWithVoxelPool(
        "smallzoom_canvas",
        kCanvasSize,
        kPoolSize,
        state.settings_.screenLockDetached_
    );
    IREntity::createEntity(
        C_LocalTransform{vec3(0.0f)},
        C_VoxelSetNew{kCubeSize, kColor, true, canvas.canvasEntity_}
    );
    IREntity::createEntity(
        C_LocalTransform{kDetachedPos},
        C_RotationMode{RotationMode::DETACHED_REVOXELIZE},
        canvas
    );

    // GRID twin of the same world extent — the size reference. GRID re-rasterizes
    // into the shared world pool, so its apparent size is always worldExtent ×
    // zoom (no cubeSub factor); the detached subject must match it.
    IREntity::createEntity(
        C_LocalTransform{kGridPos},
        C_RotationMode{RotationMode::GRID},
        C_VoxelSetNew{kCubeSize, kColor, true}
    );
}

// Per-trixel priority interpenetration demo (`--only interpenetrate`).
// Two STATIC world-placed DETACHED units (separate canvases) at the SAME screen
// position but different world depth: the FAR unit sits +6 along each axis, i.e.
// ≈6·(1,1,1) — pure iso DEPTH with negligible screen-space shift (the (1,1,1) axis
// is the depth axis). By world depth the near unit occludes the far one. The far
// unit carries per-trixel priority `kDepthForegroundTierCount-1` (the top voxel
// tier) via changeVoxelPriorityAll, so the stage-2 raster packs it into the
// entity-id carrier and f_trixel_to_framebuffer resolves
// tier = max(perEntityTier=0, perTrixelTier=2) = 2 — lifting every far-unit trixel
// into the most-negative reserved sub-range so it renders IN FRONT of the near
// unit regardless of true depth ("animate inside each other"). SEPARATE canvases
// are required: two voxel sets on ONE canvas resolve depth at the canvas raster
// (atomicMin), upstream of the per-trixel partition, so the occluded set's
// priority never reaches finalization.
//
// The FAR (priority) unit ROTATES: a non-identity pose routes its
// re-voxelize fill through the MODE 1 inverse resample, which authors the dest
// Voxel record GPU-side from the per-pool source grid. That grid now carries
// `reserved`, so the per-trixel tier survives rotation — a spinning detached
// solid keeps its depth priority. Under `--no-spin --no-auto-rotate` the far
// unit holds its fixed non-cardinal pose, so `--depth-probe <overlap>` reads a
// deterministic `tier=2` (depth_probe.hpp, part G); the near unit stays static
// (MODE 0). Default priority 0 ⇒ no override (near unit wins, world-placed depth).
void spawnPerTrixelInterpenetration(CanvasStressState &state) {
    // Near unit — ordinary world-tier voxels (priority 0), static (MODE 0).
    spawnPriorityDetachedUnit(
        state,
        {"interpenetrate_canvas_", 0, vec3(0.0f, 0.0f, 0.0f), Color{80, 110, 235, 255}}
    );
    // Far unit — +6 along each axis (behind, ~same screen position), top voxel
    // tier, ROTATED so the carrier rides the MODE 1 fill.
    spawnPriorityDetachedUnit(
        state,
        {
            "interpenetrate_canvas_",
            1,
            vec3(6.0f, 6.0f, 6.0f),
            Color{235, 80, 80, 255},
            static_cast<std::uint8_t>(IRRender::kDepthForegroundTierCount - 1),
            0,
            true,
        }
    );
}

// Angular-impulse demo (`--only impulse`): the same carved L-prism on both
// rotation paths, each at rest until its C_ImpulseKick fires. The L is carved
// out of a full box, so the GRID set's allocation is larger than its shape and
// the re-voxelize span cap has room at off-axis poses.
void spawnImpulseSolids() {
    const C_AngularVelocity atRest{vec3(0.0f, 0.0f, 1.0f), 0.0f, kImpulseDampingPerFrame};

    // Index 4: clear of the revox group's 0-3 canvas names.
    const EntityId detached = spawnDetachedReVoxelizeSolid(
        4,
        vec3(-kImpulseHalfSpacing, kImpulseHalfSpacing, kReVoxProbeHeight),
        vec4(0.0f, 0.0f, 0.0f, 1.0f),
        kImpulseDetachedAxis,
        0.0f,
        Color{255, 150, 60, 255},
        /*carveAsymmetric=*/true,
        /*multiColor=*/true
    );
    IREntity::setComponent(detached, atRest);
    IREntity::setComponent(
        detached,
        C_ImpulseKick{kImpulseKickTick, kImpulseDetachedAxis, kImpulseRadPerFrame}
    );

    const EntityId grid = IREntity::createEntity(
        C_LocalTransform{vec3(kImpulseHalfSpacing, -kImpulseHalfSpacing, kReVoxProbeHeight)},
        C_RotationMode{RotationMode::GRID},
        atRest,
        C_ImpulseKick{kImpulseKickTick, kImpulseGridAxis, kImpulseRadPerFrame},
        C_VoxelSetNew{kReVoxSolidSize, Color{70, 210, 210, 255}, true}
    );
    IREntity::getComponent<C_VoxelSetNew>(grid).carve([](vec3 pos) {
        return pos.x > 0.0f && pos.y > 0.0f;
    });
}

// Per-ENTITY priority-swap orbit demo (`--only orbitswap`).
// Two world-placed DETACHED units (SEPARATE canvases) at the SAME screen position
// but different world depth: the FAR unit sits +6 along each axis, i.e. ≈6·(1,1,1)
// — pure iso DEPTH with negligible screen-space shift. By world depth the NEAR unit
// (priority 0) occludes the FAR one, so priority is load-bearing: the FAR unit
// carries C_EntityCanvas::depthPriority_ = 1 (entity-foreground → tier 1), lifting
// its whole canvas into the reserved near band so it renders IN FRONT of the near
// unit regardless of true depth — a clean tier decision, not a z-fight flicker.
// Under the default camera yaw-ramp (--auto-rotate) the pair rotates about the
// world-origin focus while the FAR unit stays authoritatively in front across all
// yaws (swap-not-flicker). Gate deterministically with
// `--only orbitswap --no-spin --no-auto-rotate --depth-probe-assert <overlap>,tier=1`
// (scripts/depth-tier-verify.py --only orbitswap --tier 1): the composite winner at
// the overlap decodes tier 1; a dropped carrier would decode tier 0 and FAIL.
void spawnPerEntityPrioritySwap(CanvasStressState &state) {
    // Near unit — ordinary world-tier voxels (priority 0), static (identity),
    // occludes by true depth.
    spawnPriorityDetachedUnit(
        state,
        {"orbitswap_canvas_", 0, vec3(0.0f, 0.0f, 0.0f), Color{80, 110, 235, 255}}
    );
    // Far unit — +6 along each axis (behind, ~same screen position), entity-fg
    // priority so it wins the composite contest at tier 1. ROTATED so its wider
    // silhouette keeps the probe pixel on it across the whole camera-yaw suite.
    spawnPriorityDetachedUnit(
        state,
        {"orbitswap_canvas_", 1, vec3(6.0f, 6.0f, 6.0f), Color{235, 80, 80, 255}, 0, 1, true}
    );
}

Color compositePaletteColor(int index) {
    constexpr Color kPalette[]{
        {230, 70, 70, 255},
        {70, 210, 90, 255},
        {80, 110, 230, 255},
        {230, 200, 60, 255},
        {210, 90, 220, 255},
        {70, 210, 210, 255},
    };
    return kPalette[index % 6];
}

// `--only sharedparts`: three proof solids spinning at distinct rates in one
// canvas, plus a bar spinning through the centre cube — two groups authoring
// the same dest cells, the overlap the shared lattice has to resolve.
// `--focus-part <i>` centres part i alone on screen for the revox-face metric.
void spawnSharedParts(CanvasStressState &state) {
    const IRArgs::Parser &args = IREngine::args();
    const float spin = state.settings_.noSpin_ ? 0.0f : kReVoxSpinPerFrame;
    const int benchCount = args.getInt("--parts-count");
    if (benchCount > 0) {
        spawnPartsBench(
            state,
            IRMath::min(benchCount, 48),
            args.getFlag("--separate-canvases"),
            spin
        );
        return;
    }
    const int focusPart = IRMath::clamp(args.getInt("--focus-part"), -1, kSharedPartCount - 1);
    // Whole-cell host offset: the focused part lands on the world origin on
    // the same lattice its single-canvas twin rasters on.
    const vec3 hostWorld = focusPart >= 0 ? -kSharedParts[focusPart].offset_ : vec3(0.0f);
    const CompositeHost host =
        spawnCompositeHost(state, "shared_parts", C_LocalTransform{hostWorld}, 0.0f);
    for (int i = 0; i < kSharedPartCount; ++i) {
        const SharedPartFixture &fixture = kSharedParts[i];
        const EntityId part = spawnCanvasPart(
            host.entity_,
            C_LocalTransform{
                hostWorld + fixture.offset_,
                IRMath::quatAxisAngle(
                    IRMath::normalize(fixture.rotationAxis_),
                    fixture.rotationAngle_
                )
            },
            kReVoxSolidSize,
            fixture.color_,
            fixture.spinAxis_,
            spin * fixture.spinRateScale_
        );
        if (fixture.carve_) {
            C_VoxelSetNew &voxelSet = IREntity::getComponent<C_VoxelSetNew>(part);
            voxelSet.carve([](vec3 pos) { return pos.x > 0.0f && pos.y > 0.0f; });
        }
    }
    if (focusPart < 0) {
        spawnCanvasPart(
            host.entity_,
            C_LocalTransform{
                hostWorld,
                IRMath::quatAxisAngle(IRMath::normalize(vec3(0.2f, 0.3f, 1.0f)), 0.6f)
            },
            ivec3(20, 4, 4),
            Color{235, 235, 240, 255},
            vec3(0.0f, 0.0f, 1.0f),
            spin * 3.4f
        );
    }
}

void spawnDetachScene(CanvasStressState &state) {
    const float spin = state.settings_.noSpin_ ? 0.0f : kReVoxSpinPerFrame;
    state.composite_.detachHost_ = spawnCompositeHost(
        state,
        "detach_host",
        C_LocalTransform{vec3(0.0f), IRMath::quatAxisAngle(vec3(0.0f, 0.0f, 1.0f), 0.5f)},
        spin * 0.5f
    );
    const EntityId host = state.composite_.detachHost_.entity_;
    // The body stays hosted throughout: the host canvas keeps drawing while
    // its other parts come and go.
    const EntityId body = spawnCanvasPart(
        host,
        C_LocalTransform{vec3(0.0f)},
        ivec3(8, 8, 8),
        Color{150, 160, 175, 255},
        vec3(0.0f, 0.0f, 1.0f),
        0.0f
    );
    IREntity::setParent(body, host);
    constexpr vec3 kOffsets[kDetachPartCount]{
        {18.0f, 0.0f, 0.0f},
        {-18.0f, 0.0f, 0.0f},
        {0.0f, 18.0f, 0.0f},
    };
    constexpr vec3 kAxes[kDetachPartCount]{
        {1.0f, 0.0f, 0.0f},
        {0.0f, 1.0f, 0.0f},
        {1.0f, 1.0f, 1.0f},
    };
    constexpr Color kColors[kDetachPartCount]{
        {235, 110, 90, 255},
        {110, 215, 120, 255},
        {110, 150, 240, 255},
    };
    for (int i = 0; i < kDetachPartCount; ++i) {
        const EntityId part = spawnCanvasPart(
            host,
            C_LocalTransform{
                kOffsets[i],
                IRMath::quatAxisAngle(IRMath::normalize(kAxes[i]), IRMath::kQuarterPi)
            },
            ivec3(6, 6, 6),
            kColors[i],
            kAxes[i],
            spin * (1.0f + 0.5f * static_cast<float>(i))
        );
        IREntity::setParent(part, host);
        state.composite_.detachParts_[i].entity_ = part;
    }
}

} // namespace CanvasStress
