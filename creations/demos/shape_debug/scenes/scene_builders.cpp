#include "scenes.hpp"

#include <irreden/ir_engine.hpp>
#include <irreden/ir_entity.hpp>
#include <irreden/ir_profile.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/render/per_axis_surface_lighting.hpp>
#include <irreden/math/sdf.hpp>

#include <irreden/voxel/dense_bridge.hpp>

#include "../sdf_voxel_scene.hpp"
#include "../gui_test/pointer_pick_fixtures.hpp"
#include "../shape_debug_args.hpp"
#include "../shape_debug_verification.hpp"

#include <cstdint>
#include <string>
#include <irreden/entity/components/component_local_transform.hpp>
#include <irreden/voxel/components/component_voxel_set.hpp>
#include <irreden/voxel/components/component_voxel_pool.hpp>
#include <irreden/voxel/components/component_shape_descriptor.hpp>
#include <irreden/voxel/components/component_joint.hpp>
#include <irreden/voxel/components/component_skeleton.hpp>

#include <irreden/render/cursor_pivot.hpp>

namespace IRShapeDebug {

void SceneBuilder::applyCheckerboard(C_VoxelSetNew &voxelSet, Color baseColor) {
    for (int i = 0; i < voxelSet.numVoxels_; ++i) {
        if (voxelSet.voxels()[i].color_.alpha_ == 0)
            continue;
        ivec3 cellPos = IRMath::roundVec3HalfUp(voxelSet.positions()[i].pos_);
        Color c = baseColor;
        if (((cellPos.x + cellPos.y + cellPos.z) & 1) != 0) {
            c.red_ = static_cast<std::uint8_t>(c.red_ * 0.55f);
            c.green_ = static_cast<std::uint8_t>(c.green_ * 0.55f);
            c.blue_ = static_cast<std::uint8_t>(c.blue_ * 0.55f);
        }
        voxelSet.voxels()[i].color_ = c;
    }
    voxelSet.markPoolRecordsChanged();
}

// Bounding half-extent mirroring the GPU formula in
// system_shapes_to_trixel.hpp / c_shapes_to_trixel_body.glsl, so that CPU depth
// normalization uses the exact same range as the GPU shader.
// Classic HSV->RGB (h,s,v in [0,1]) matching the shader's hsvToRgb helper.
vec3 SceneBuilder::hsvToRgbCpu(vec3 c) {
    const vec4 K(1.0f, 2.0f / 3.0f, 1.0f / 3.0f, 3.0f);
    vec3 p = IRMath::abs(IRMath::fract(vec3(c.x) + vec3(K)) * 6.0f - vec3(K.w));
    return c.z * IRMath::mix(vec3(K.x), IRMath::clamp(p - vec3(K.x), vec3(0.0f), vec3(1.0f)), c.y);
}

// Color each active voxel by its LOCAL iso-depth (x+y+z), normalized to
// [0,1] across the shape's bounding dExtent.  Matches the GPU depth-color
// path in c_shapes_to_trixel_body.glsl exactly, so the voxel-pool mirror is
// indistinguishable from the SDF render.
void SceneBuilder::applyDepthColor(
    C_VoxelSetNew &voxelSet, IRRender::ShapeType type, vec4 sdfParams
) {
    auto sdfType = static_cast<IRMath::SDF::ShapeType>(type);
    vec3 boundingHalf = IRMath::SDF::boundingHalf(sdfType, sdfParams);
    // Match GPU: in iso camera convention, smaller d = closer, so visible
    // window is [-dColor, +dColor/3] and front → t=0 (red), back → t=1.
    float dColor = boundingHalf.x + boundingHalf.y + boundingHalf.z;
    float denom = IRMath::max((4.0f / 3.0f) * dColor, 1.0f);

    for (int i = 0; i < voxelSet.numVoxels_; ++i) {
        if (voxelSet.voxels()[i].color_.alpha_ == 0)
            continue;
        ivec3 cellPos = IRMath::roundVec3HalfUp(voxelSet.positions()[i].pos_);
        float d = static_cast<float>(cellPos.x + cellPos.y + cellPos.z);
        float t = IRMath::clamp((d + dColor) / denom, 0.0f, 1.0f);
        vec3 rgb = hsvToRgbCpu(vec3(0.66f * t, 1.0f, 1.0f));
        Color c{
            static_cast<std::uint8_t>(IRMath::clamp(rgb.x, 0.0f, 1.0f) * 255.0f),
            static_cast<std::uint8_t>(IRMath::clamp(rgb.y, 0.0f, 1.0f) * 255.0f),
            static_cast<std::uint8_t>(IRMath::clamp(rgb.z, 0.0f, 1.0f) * 255.0f),
            255
        };
        voxelSet.voxels()[i].color_ = c;
    }
    voxelSet.markPoolRecordsChanged();
}

// The centered grid fixes the sampling phase: even sizes put cell centers half
// a voxel off the entity-position lattice. Baking preserves that authored phase.
EntityId SceneBuilder::createVoxelPoolShapeSized(
    vec3 position, IRRender::ShapeType type, vec4 shapeParams, Color color, ivec3 size
) {
    const auto dense = IRPrefab::Voxel::bakeSdfGrid(size, type, shapeParams, color);
    EntityId entity = IREntity::createEntity(
        C_LocalTransform{position},
        IRPrefab::DenseVoxel::toComponent(dense, EntityAnchor::CENTER)
    );
    auto &vs = IREntity::getComponent<C_VoxelSetNew>(entity);

    auto sdfType = static_cast<IRMath::SDF::ShapeType>(type);
    vec4 sdfParams = IRMath::SDF::effectiveParams(sdfType, shapeParams);

    int activeCount = 0;
    for (const auto &voxel : vs.voxels()) {
        activeCount += voxel.color_.alpha_ != 0;
    }
    // Debug tint is opt-in: --depth-color visualizes z-bands; --checkerboard
    // distinguishes adjacent same-color voxels. Default is plain shape color
    // — the checkerboard path was flickering frame-to-frame and breaking
    // visual regression tests.
    if (m_state.depthColor_) {
        applyDepthColor(vs, type, sdfParams);
        // Set the scatter path's per-pixel depth-color mode so non-cardinal
        // yaw evaluates hue continuously in the fragment shader.
        vec3 bh = IRMath::SDF::boundingHalf(sdfType, sdfParams);
        IRRender::setDepthColorDebug(true, bh.x + bh.y + bh.z);
    } else if (m_state.checkerboard_) {
        applyCheckerboard(vs, color);
    }

    IR_LOG_INFO(
        "VoxelPool shape entity={} canvas={} total={} active={}",
        entity,
        vs.canvasEntity_,
        vs.numVoxels_,
        activeCount
    );
    return entity;
}

// createVoxelPoolShapeSized over the odd, lattice-centered box of half-extent
// @p halfExtent.
EntityId SceneBuilder::createVoxelPoolShape(
    vec3 position, IRRender::ShapeType type, vec4 shapeParams, Color color, ivec3 halfExtent
) {
    return createVoxelPoolShapeSized(position, type, shapeParams, color, halfExtent * 2 + ivec3(1));
}

// Directly-authored asymmetric voxel figure — the non-uniform stress case for
// analytic per-axis-scatter edge coverage. Unlike the symmetric SDF
// primitives, it has appendages (a horizontal right arm, a RAISED diagonal
// staircase left arm, two legs in an offset stance) and slanted, non-axis-aligned
// surface planes (the staircase arm + a head visor), so under camera Z-yaw many
// differently-oriented silhouette edges face the camera at once — exactly where a
// corner-spike / dashing / seam regression would show. Centred at origin so
// --spin-shape's yaw-about-origin keeps it screen-locked. Opt-in (--spin-shape
// figure); never in the default scene, so committed references stay byte-identical.
EntityId SceneBuilder::createCustomVoxelFigure(vec3 position, Color color) {
    const ivec3 size{13, 9, 17}; // centred: x[-6,6] y[-4,4] z[-8,8] — demo native scale
    EntityId entity =
        IREntity::createEntity(C_LocalTransform{position}, C_VoxelSetNew{size, color, true});
    auto &vs = IREntity::getComponent<C_VoxelSetNew>(entity);

    const auto box = [](int v, int lo, int hi) { return v >= lo && v <= hi; };
    const auto solid = [&](int x, int y, int z) -> bool {
        if (box(x, -2, 2) && box(y, -1, 1) && box(z, -3, 4))
            return true; // torso
        if (box(x, -1, 1) && box(y, -1, 1) && box(z, 5, 7))
            return true; // head (adjacent to torso top at z=4)
        if (box(x, 3, 5) && box(y, 0, 1) && box(z, 1, 2))
            return true;               // right arm (box appendage)
        for (int s = 0; s <= 3; ++s) { // left arm (raised staircase)
            if (x == -3 - s && box(y, -1, 0) && z == 3 + s)
                return true;
        }
        if (box(x, -2, -1) && box(y, -1, 1) && box(z, -8, -4))
            return true; // left leg
        if (box(x, 1, 2) && box(y, 0, 2) && box(z, -8, -4))
            return true;               // right leg (offset stance)
        for (int s = 0; s <= 1; ++s) { // head visor (slanted plane)
            if (box(x, -1, 1) && y == 2 + s && z == 6 - s)
                return true;
        }
        return false;
    };

    int activeCount = 0;
    vs.editVoxels([&](int, C_Voxel &voxel, vec3 p) {
        if (!solid(IRMath::round(p.x), IRMath::round(p.y), IRMath::round(p.z))) {
            voxel.deactivate();
        } else {
            ++activeCount;
        }
    });
    IR_LOG_INFO(
        "Custom voxel figure entity={} canvas={} size=({},{},{}) active={}",
        entity,
        vs.canvasEntity_,
        size.x,
        size.y,
        size.z,
        activeCount
    );
    return entity;
}

// Create an SDF shape entity at the given position.
EntityId
SceneBuilder::createSDFShape(vec3 position, IRRender::ShapeType type, vec4 params, Color color) {
    C_ShapeDescriptor desc{type, params, color};
    // Same opt-in debug-tint toggle as createVoxelPoolShape, applied GPU-side
    // via shader flags. Default is no tint — the checkerboard path flickered
    // frame-to-frame on this side too.
    if (m_state.depthColor_) {
        desc.flags_ |= IRRender::SHAPE_FLAG_DEPTH_COLOR;
    } else if (m_state.checkerboard_) {
        desc.flags_ |= IRRender::SHAPE_FLAG_CHECKERBOARD;
    }
    EntityId entity = IREntity::createEntity(C_LocalTransform{position}, desc);
    auto &sd = IREntity::getComponent<C_ShapeDescriptor>(entity);
    IR_LOG_INFO(
        "SDF shape entity={} canvas={} type={} params=({},{},{},{})",
        entity,
        sd.canvasEntity_,
        static_cast<int>(type),
        params.x,
        params.y,
        params.z,
        params.w
    );
    return entity;
}

void SceneBuilder::initVoxelEntityCubeScene() {
    IR_LOG_INFO("--- Voxel-entity cube fixture scene ---");
    for (int z = 0; z < kVoxelEntityCubeSize; ++z) {
        for (int y = 0; y < kVoxelEntityCubeSize; ++y) {
            for (int x = 0; x < kVoxelEntityCubeSize; ++x) {
                createCornerVoxel(kVoxelEntityCubeOrigin + vec3(x, y, z), kVoxelEntityCubeColor);
            }
        }
    }
    IREntity::createEntity(
        C_LocalTransform{kVoxelEntityCubeOrigin + kVoxelEntityCubeTwinOffset},
        C_VoxelSetNew{
            ivec3(kVoxelEntityCubeSize),
            kVoxelEntityCubeColor,
            IRComponents::EntityAnchor::CORNER
        }
    );
    setupCanvasLighting();
}

// The off-axis GPU-skinned pose escapes the occluder while its unskinned CPU
// mirror sits behind it. Keeping the transformed set in its own chunk makes
// the GPU-transform exclusion the only reason the visible pose survives NONE.
void SceneBuilder::createGpuVoxelTransformSmoke() {
    const ivec3 size{17, 1, 1};
    const ivec3 occluderSize{67, 67, 1};
    const vec4 rot =
        IRMath::quatAxisAngle(IRMath::normalize(vec3(0.3f, 0.7f, 0.5f)), IRMath::kQuarterPi);

    // Tile the conservative Hi-Z footprint, including its neighboring-texel
    // border, at a depth well in front of the bind-pose chunk query.
    for (const float isoX : {-32.0f, 32.0f}) {
        for (const float isoY : {-32.0f, 32.0f}) {
            IREntity::createEntity(
                C_LocalTransform{IRRender::unprojectView(vec2(isoX, isoY), -192.0f)},
                C_VoxelSetNew{occluderSize, Color{220, 90, 80, 255}, EntityAnchor::CENTER}
            );
        }
    }
    auto &pool = IREntity::getComponent<C_VoxelPool>(IRRender::getActiveCanvasEntity());
    // Give the transformed actor a whole chunk so the negative control can
    // reject it without also rejecting an occluder.
    const int alignment =
        (IRRender::kVoxelChunkSize - pool.getLiveVoxelCount() % IRRender::kVoxelChunkSize) %
        IRRender::kVoxelChunkSize;
    if (alignment > 0) {
        IREntity::createEntity(
            C_LocalTransform{vec3(256.0f)},
            C_VoxelSetNew{ivec3{alignment, 1, 1}, Color{0, 0, 0, 0}}
        );
    }

    const EntityId entity = IREntity::createEntity(
        C_LocalTransform{},
        C_VoxelSetNew{size, Color{120, 220, 160, 255}, EntityAnchor::CENTER}
    );
    auto &vs = IREntity::getComponent<C_VoxelSetNew>(entity);
    for (C_Voxel &voxel : vs.voxels()) {
        voxel.bone_id_ = 0;
    }
    vs.markPoolRecordsChanged();

    const EntityId joint =
        IREntity::createEntity(C_Joint{}, C_LocalTransform{vec3(192.0f, 0.0f, 0.0f), rot});
    IREntity::setParent(joint, entity);
    C_Skeleton skeleton;
    skeleton.joints_ = {joint};
    skeleton.bindPose_ = {
        IRMath::SQT{vec3(1.0f), vec4(0.0f, 0.0f, 0.0f, 1.0f), vec3(0.0f)},
    };
    IREntity::setComponent(entity, skeleton);
    IR_LOG_INFO(
        "GPU voxel-transform occlusion smoke off-axis=(0.3,0.7,0.5) "
        "entity={} canvas={} start={} voxels={} joint={}",
        entity,
        vs.canvasEntity_,
        vs.voxelStartIdx_,
        vs.numVoxels_,
        joint
    );
    IREntity::createEntity(
        C_LocalTransform{vec3(256.0f)},
        C_VoxelSetNew{ivec3{IRRender::kVoxelChunkSize - size.x, 1, 1}, Color{0, 0, 0, 0}}
    );
}

// Spawn one 2-bone rigged voxel bar skinned through the per-voxel bone→slot
// seed path. The bar spans x ∈ [-8, 8]; voxels left of the midpoint
// are painted bone 0 (root, at the left end), the rest bone 1 (elbow, at the
// midpoint, posed 30° off its bind rotation). UPDATE_JOINT_MATRICES allocates
// the skeleton's slot block on its first tick and auto-seeds binding 17 with
// `slotBase + bone_id`, so the right half visibly bends about the midpoint —
// a rigid entity transform cannot produce that, making the bend direct proof
// the per-voxel slots route through the joint skin matrices. Opt-in
// (--skin-smoke) so the default scene stays byte-identical.
void SceneBuilder::createSkinnedVoxelSmoke() {
    const vec3 position = vec3(0.0f, 16.0f, -14.0f);
    const ivec3 size = ivec3(17, 3, 3);

    EntityId rigRoot = IREntity::createEntity(
        C_LocalTransform{position},
        C_VoxelSetNew{size, Color{220, 140, 100, 255}, true}
    );
    auto &vs = IREntity::getComponent<C_VoxelSetNew>(rigRoot);

    // Paint bone ids from each voxel's entity-local x: left half follows the
    // root bone, right half the elbow.
    for (std::size_t i = 0; i < vs.voxels().size(); ++i) {
        vs.voxels()[i].bone_id_ = (vs.positions()[i].pos_.x < 0.0f) ? 0 : 1;
    }
    vs.markPoolRecordsChanged();

    // Root joint at the bar's left end; elbow at the midpoint, CHILD_OF the
    // root with a +8 local offset and posed 30° about +Y away from its rest.
    // bindPose_ holds the rig-root-local REST chain (no pose rotation), so the
    // elbow's skin matrix is non-identity and bends the right half.
    EntityId rootJoint =
        IREntity::createEntity(C_Joint{}, C_LocalTransform{vec3(-8.0f, 0.0f, 0.0f)});
    IREntity::setParent(rootJoint, rigRoot);
    const vec4 elbowPose = IRMath::quatAxisAngle(vec3(0.0f, 1.0f, 0.0f), IRMath::kPi / 6.0f);
    EntityId elbowJoint =
        IREntity::createEntity(C_Joint{}, C_LocalTransform{vec3(8.0f, 0.0f, 0.0f), elbowPose});
    IREntity::setParent(elbowJoint, rootJoint);

    C_Skeleton skeleton;
    skeleton.joints_ = {rootJoint, elbowJoint};
    skeleton.bindPose_ = {
        IRMath::SQT{vec3(1.0f), vec4(0.0f, 0.0f, 0.0f, 1.0f), vec3(-8.0f, 0.0f, 0.0f)},
        IRMath::SQT{vec3(1.0f), vec4(0.0f, 0.0f, 0.0f, 1.0f), vec3(0.0f, 0.0f, 0.0f)},
    };
    IREntity::setComponent(rigRoot, skeleton);

    IR_LOG_INFO(
        "Skinned voxel smoke entity={} canvas={} voxels={} joints={}",
        rigRoot,
        vs.canvasEntity_,
        vs.numVoxels_,
        skeleton.joints_.size()
    );
}

// ---------------------------------------------------------------------------
// Shape definitions — each entry produces one voxel-pool entity and one
// SDF entity, placed side by side for visual comparison.
// ---------------------------------------------------------------------------

// Minimal scene for --pivot-focus-demo: a tall, off-center pillar plus
// four distinct ground markers ringing it (one per world cardinal). The dedicated
// shot table pins the camera Z-yaw pivot on the pillar's true center, so the
// pillar holds dead-center while the markers visibly orbit it; with
// --pivot-origin the z=0 origin pivot swings the whole group in an arc. Isolated
// from the cluttered default scene so the pin is unambiguous.
void SceneBuilder::initPivotFocusScene() {
    IR_LOG_INFO("--- Camera pivot-focus demo scene ---");
    // Pillar at kPivotPillarCenter (z 0..20, off the world origin in x/y).
    createVoxelPoolShape(
        kPivotPillarCenter,
        IRRender::ShapeType::BOX,
        vec4(5, 5, 21, 0),
        Color{230, 200, 120, 255},
        ivec3(2, 2, 10)
    );
    // Asymmetric ground markers (z just above 0) so rotation is legible and its
    // direction unambiguous — distinct colors at +X / +Y / -X / -Y of the pillar.
    struct Marker {
        vec3 offset_;
        Color color_;
    };
    const Marker markers[] = {
        {vec3(14.0f, 0.0f, 0.0f), Color{220, 80, 80, 255}},
        {vec3(0.0f, 14.0f, 0.0f), Color{80, 120, 220, 255}},
        {vec3(-14.0f, 0.0f, 0.0f), Color{90, 200, 110, 255}},
        {vec3(0.0f, -14.0f, 0.0f), Color{210, 110, 210, 255}},
    };
    for (const auto &m : markers) {
        const vec3 pos = vec3(kPivotPillarCenter.x, kPivotPillarCenter.y, 1.0f) + m.offset_;
        createVoxelPoolShape(
            pos,
            IRRender::ShapeType::BOX,
            vec4(3, 3, 3, 0),
            m.color_,
            ivec3(1, 1, 1)
        );
    }
}

// Minimal scene for --pivot-verify: ONE bright vertical voxel cylinder centered
// on the active block's probe point, nothing else. The scorer uses a
// whole-frame THRESHOLD mask (any lit pixel), which is immune to the
// shading-orientation bias that contaminates a color-locked mask: sun/AO
// shading rotates with camera yaw, so a mask that keys on the lit base color
// tracks the lit faces and fabricates an orbit-like centroid swing on
// perfectly pinned geometry.
void SceneBuilder::initPivotVerifyScene() {
    IR_LOG_INFO(
        "--- Pivot-verify probe scene ({}) ---",
        pivotVerifyBlockName(m_state.pivotVerifyBlock_)
    );
    const vec3 center = pivotVerifyProbeCenter(m_state);
    if (m_state.pivotVerifySdf_) {
        createSDFShape(
            center,
            IRRender::ShapeType::CYLINDER,
            pivotVerifyProbeParams(m_state),
            Color{235, 235, 235, 255}
        );
    } else {
        createVoxelPoolShapeSized(
            center,
            IRRender::ShapeType::CYLINDER,
            pivotVerifyProbeParams(m_state),
            Color{235, 235, 235, 255},
            pivotVerifyProbeGridSize(m_state)
        );
    }
    // Spawn the cursor-pivot marker up front, hidden — cursorLatchOnFrame only
    // reveals it, once the latch resolves. It cannot be spawned from that hook:
    // the hook runs inside the RENDER pipeline, past SHAPES_TO_TRIXEL, so a
    // marker created there never reaches the render archetype (measured: zero
    // pixels changed). The real drag path spawns from CAMERA_MOUSE_ROTATE — also
    // a RENDER-pipeline system, but registered BEFORE SHAPES_TO_TRIXEL (this
    // demo splices standardControlSystems() at the head of renderPipeline), so
    // its spawn is visible to the pass the same frame. Ordering relative to
    // SHAPES_TO_TRIXEL is what decides this, not which pipeline the spawner
    // lives in.
    if (m_state.cursorPivotIndicator_) {
        m_state.cursorLatchIndicator_ = IRPrefab::CursorPivot::createIndicator();
    }
    IR_LOG_INFO(
        "Pivot-verify scene: block '{}' probe {} cylinder at ({},{},{})",
        pivotVerifyBlockName(m_state.pivotVerifyBlock_),
        m_state.pivotVerifySdf_ ? "SDF" : "voxel",
        center.x,
        center.y,
        center.z
    );
}

// Map a --spin-shape token to its ShapeType. Tokens match the lower-cased
// fixture shapes below; returns false (leaving `out` untouched) on an unknown
// name so the caller can diagnose it.
bool SceneBuilder::spinShapeTypeFromName(const std::string &name, IRRender::ShapeType &out) {
    struct SpinShapeName {
        const char *token_;
        IRRender::ShapeType type_;
    };
    static const SpinShapeName kSpinShapeNames[] = {
        {"box", IRRender::ShapeType::BOX},
        {"sphere", IRRender::ShapeType::SPHERE},
        {"cylinder", IRRender::ShapeType::CYLINDER},
        {"ellipsoid", IRRender::ShapeType::ELLIPSOID},
        {"cone", IRRender::ShapeType::CONE},
        {"torus", IRRender::ShapeType::TORUS},
        {"wedge", IRRender::ShapeType::WEDGE},
        {"curved_panel", IRRender::ShapeType::CURVED_PANEL},
    };
    for (const auto &entry : kSpinShapeNames) {
        if (name == entry.token_) {
            out = entry.type_;
            return true;
        }
    }
    return false;
}

// Lighting settings shared by the full fixture scene and the --spin-shape
// single-shape scene. worldRender() owns the active canvas attachment.
void SceneBuilder::setupCanvasLighting() {
    EntityId mainCanvas = IRRender::getActiveCanvasEntity();
    IR_LOG_INFO("Active canvas entity: {}", mainCanvas);

    // Default sun direction: high and slightly off-axis so every demo
    // shape casts a visible shadow without any further setup.
    IRRender::setSunDirection(vec3(0.35f, 0.85f, -0.4f));
    IRRender::setAOEnabled(!IREngine::args().getFlag("--no-ao"));
    IRRender::setSunShadowsEnabled(!IREngine::args().getFlag("--no-shadows"));
    if (IREngine::args().getFlag("--surface-lighting")) {
        IRPrefab::PerAxisSurfaceLighting::setEnabled(true);
    }
}

void SceneBuilder::initRotationPickScene() {
    initRotationPickFixture(m_state);
}

void SceneBuilder::initSdfVoxelScene() {
    m_state.sdfVoxelMemory_ = SdfVoxelScene::initialize(
        m_state.sdfVoxelMode_ == SdfVoxelMode::BAKED,
        IREngine::args().getFlag("--sdf-voxel-blockers"),
        m_state.sdfVoxelPose_,
        !IREngine::args().getFlag("--no-local-lights"),
        m_state.sdfVoxelPresentation_,
        IREngine::args().getInt("--sdf-voxel-density"),
        IREngine::args().getInt("--sdf-voxel-copies"),
        IREngine::args().getFlag("--sdf-voxel-overlap"),
        IREngine::args().getFlag("--sdf-voxel-motion")
    );
    setupCanvasLighting();
}

void SceneBuilder::initMovingCasterScene() {
    IR_LOG_INFO("--- Moving sub-voxel caster scene ---");
    IREntity::createEntity(
        C_LocalTransform{vec3(0.0f, 0.0f, 4.0f)},
        C_VoxelSetNew{ivec3(40, 40, 1), Color{150, 150, 160, 255}, true}
    );
    m_state.movingCasterEntity_ = IREntity::createEntity(
        C_LocalTransform{kMovingCasterStart},
        C_VoxelSetNew{ivec3(4, 4, 4), Color{220, 140, 100, 255}, true}
    );
    setupCanvasLighting();
    IRRender::setSunDirection(kMovingCasterSunDirection);
    IRRender::setVoxelRenderSubdivisions(kMovingCasterSubdivisions);
}

void SceneBuilder::initGpuVoxelSmokeScene() {
    IR_LOG_INFO("--- GPU voxel-position prepass occlusion smoke ---");
    IRRender::setSubdivisionMode(IRRender::SubdivisionMode::NONE);
    createGpuVoxelTransformSmoke();
    setupCanvasLighting();
}

} // namespace IRShapeDebug
