#include "scenes.hpp"

#include <irreden/ir_engine.hpp>
#include <irreden/ir_entity.hpp>
#include <irreden/ir_profile.hpp>
#include <irreden/ir_constants.hpp>

#include <irreden/asset/voxel_set_format.hpp>
#include <irreden/voxel/dense_bridge.hpp>
#include <irreden/script/lua_script.hpp>

#include "../lod_scene.hpp"
#include "../lod_zoom_profile_scene.hpp"
#include "../gui_test/gui_shot_tests.hpp"
#include "../gui_test/lod_prefab_scenes.hpp"
#include "../gui_test/pointer_pick_fixtures.hpp"

#include <algorithm>
#include <span>
#include <vector>
#include <irreden/entity/components/component_local_transform.hpp>
#include <irreden/voxel/components/component_voxel_set.hpp>
#include <irreden/voxel/components/component_voxel_pool.hpp>
#include <irreden/voxel/voxel_pool_api.hpp>
#include <irreden/voxel/components/component_shape_descriptor.hpp>
#include <irreden/render/components/component_canvas_light_volume.hpp>
#include <irreden/render/components/component_light_source.hpp>
#include <irreden/render/components/component_light_blocker.hpp>

#include <irreden/common/components/component_rotation_mode.hpp>
#include <irreden/common/rotation_mode.hpp>
#include <irreden/render/entity_canvas.hpp>
#include <irreden/render/hover_help_state.hpp>
#include <irreden/render/text.hpp>
#include <irreden/render/widgets.hpp>

namespace IRShapeDebug {

namespace {
// tickVxsPlayback casts kFPS / fps to int, so the floor keeps the quotient
// representable; past the tick rate every tick would advance a frame anyway.
constexpr float kVxsMinFps = 0.01f;
constexpr float kVxsMaxFps = static_cast<float>(IRConstants::kFPS);

struct ShapeTestCase {
    const char *label_;
    IRRender::ShapeType type_;
    vec4 params_;
    ivec3 halfExtent_;
    Color color_;
};
} // namespace

void SceneBuilder::showVxsFrame(int index) {
    if (m_state.vxsEntity_ == IREntity::kNullEntity || m_state.vxsFrames_.empty())
        return;
    const std::vector<IRComponents::C_Voxel> &frame =
        m_state.vxsFrames_[static_cast<std::size_t>(index) % m_state.vxsFrames_.size()];
    auto &set = IREntity::getComponent<IRComponents::C_VoxelSetNew>(m_state.vxsEntity_);
    if (frame.size() != set.voxels().size())
        return;
    std::copy(frame.begin(), frame.end(), set.voxels().begin());
    // The pool's active mask mirrors alpha but lives outside the voxel records, so
    // without this the swap renders a blend of the two poses.
    set.resyncAfterRawEdits();
}

// Counts engine ticks, not wall time: auto-capture pins one tick per render
// frame, so the cadence is the same on every host.
void SceneBuilder::tickVxsPlayback() {
    if (m_state.vxsFrames_.size() <= 1)
        return;
    const int ticksPerStep =
        IRMath::max(1, static_cast<int>(static_cast<float>(IRConstants::kFPS) / m_state.vxsFps_));
    ++m_state.vxsPlaybackTick_;
    if (m_state.vxsPlaybackTick_ % ticksPerStep != 0)
        return;
    showVxsFrame(m_state.vxsPlaybackTick_ / ticksPerStep);
}

void SceneBuilder::initAoContactProbeScene() {
    const EntityId corner = IREntity::createEntity(
        C_LocalTransform{vec3(0.0f)},
        C_VoxelSetNew{ivec3(9, 9, 5), Color{200, 80, 120, 255}, true}
    );
    IREntity::getComponent<C_VoxelSetNew>(corner).carve([](vec3 position) {
        return position.z < 1.0f && ((position.x < 0.0f && position.y < 0.0f) ||
                                     (position.x > 0.0f && position.y > 0.0f));
    });
    IREntity::createEntity(
        C_LocalTransform{vec3(12.49f, 0.49f, 0.49f)},
        C_VoxelSetNew{ivec3(5), Color{80, 120, 220, 255}, true}
    );
    auto detached =
        IRPrefab::EntityCanvas::createWithVoxelPool("aoContactDetached", ivec2(48), ivec3(8));
    detached.visible_ = false;
    IREntity::createEntity(
        C_LocalTransform{vec3(0.0f)},
        C_VoxelSetNew{ivec3(4), Color{80, 200, 120, 255}, true, detached.canvasEntity_}
    );
    const C_LocalTransform detachedTransform{vec3(-12.0f, 0.0f, 0.0f)};
    IREntity::createEntity(detachedTransform, C_RotationMode{RotationMode::DETACHED}, detached);
    setupCanvasLighting();
}

void SceneBuilder::initCullEvictTestScene() {
    IR_LOG_INFO("--- cull-invalidation fixture scene ---");
    IRPrefab::Widget::defaultTheme().font_ = IRRender::kInvalidFontId;
    initCullEvictScene(m_state);
    setupCanvasLighting();
}

void SceneBuilder::initLodScene() {
    m_state.lodSceneState_.initialize(*m_state.prefabLua_);
    setupCanvasLighting();
}

void SceneBuilder::initLodZoomProfileScene() {
    IR_LOG_INFO("--- LOD zoom-profile fixture scene ---");
    m_state.lodZoomProfileState_.initialize();
    setupCanvasLighting();
}

void SceneBuilder::initLodDenseSwapScene() {
    IR_LOG_INFO("--- DENSE LOD-swap fixture scene ---");
    IRShapeDebug::initLodDenseSwapScene();
    setupCanvasLighting();
}

void SceneBuilder::initLoadPrefabScene() {
    IR_LOG_INFO("--- Prefab manifest scene ---");
    IRShapeDebug::initLoadPrefabScene(m_state);
    setupCanvasLighting();
}

void SceneBuilder::initDefaultScene() {
    namespace HoverHelp = IRPrefab::HoverHelp;
    constexpr float kSpacingX = 16.0f;
    constexpr float kRowSeparationY = 12.0f;

    // params follow C_ShapeDescriptor conventions:
    //   BOX:          (sizeX, sizeY, sizeZ, 0)     — voxel counts per axis
    //   SPHERE:       (radius, radius, radius, 0)
    //   CYLINDER:     (radius, radius, height, 0)   — height = full height
    //   ELLIPSOID:    (2*rx, 2*ry, 2*rz, 0)        — diameters
    //   CONE:         (baseRadius, baseRadius, height, 0)
    //   TORUS:        (majorR, minorR, 0, 0)
    //   WEDGE:        (width, depth, height, 0)     — full sizes like BOX
    //   CURVED_PANEL: (width, depth, thickness, curvature)
    ShapeTestCase cases[] = {
        {"Box 7",
         IRRender::ShapeType::BOX,
         vec4(7, 7, 7, 0),
         ivec3(3, 3, 3),
         Color{100, 200, 220, 255}},

        {"Sphere r4",
         IRRender::ShapeType::SPHERE,
         vec4(4, 4, 4, 0),
         ivec3(5, 5, 5),
         Color{220, 180, 100, 255}},

        {"Cylinder",
         IRRender::ShapeType::CYLINDER,
         vec4(3, 3, 7, 0),
         ivec3(4, 4, 4),
         Color{100, 220, 140, 255}},

        {"Ellipsoid",
         IRRender::ShapeType::ELLIPSOID,
         vec4(8, 6, 4, 0),
         ivec3(5, 4, 3),
         Color{200, 130, 220, 255}},

        {"Cone",
         IRRender::ShapeType::CONE,
         vec4(4, 4, 8, 0),
         ivec3(5, 5, 4),
         Color{220, 140, 100, 255}},

        {"Torus",
         IRRender::ShapeType::TORUS,
         vec4(4, 2, 0, 0),
         ivec3(7, 7, 3),
         Color{100, 180, 220, 255}},

        {"Wedge",
         IRRender::ShapeType::WEDGE,
         vec4(7, 7, 7, 0),
         ivec3(4, 4, 4),
         Color{180, 220, 100, 255}},

        {"CurvedPanel",
         IRRender::ShapeType::CURVED_PANEL,
         vec4(8, 8, 2, 0.5f),
         ivec3(5, 5, 5),
         Color{220, 100, 180, 255}},
    };
    constexpr int kNumCases = sizeof(cases) / sizeof(cases[0]);

    // Origin-centred shapes stay screen-centred under camera yaw. The default
    // black background isolates temporal jitter; an optional neutral floor
    // permits shadow measurements without introducing local lights.
    if (!m_state.spinShapeType_.empty()) {
        if (IREngine::args().getFlag("--spin-shape-floor")) {
            const EntityId floor = createSDFShape(
                vec3(0.0f, 0.0f, 5.0f),
                IRRender::ShapeType::BOX,
                vec4(64.0f, 64.0f, 2.0f, 0.0f),
                Color{150, 150, 160, 255}
            );
            IREntity::setComponent(floor, C_LightBlocker{false, false, 0.0f});
        }
        // "figure" is the non-uniform stress case (not an SDF primitive): a
        // directly-authored asymmetric voxel set with appendages + slanted
        // planes, to verify analytic edge coverage under camera yaw.
        if (m_state.spinShapeType_ == "figure") {
            createCustomVoxelFigure(vec3(0.0f, 0.0f, 0.0f), Color{210, 180, 140, 255});
            IR_LOG_INFO("Spin-shape single fixture: custom voxel figure");
            setupCanvasLighting();
            return;
        }
        IRRender::ShapeType want;
        if (spinShapeTypeFromName(m_state.spinShapeType_, want)) {
            for (const auto &tc : cases) {
                if (tc.type_ != want) {
                    continue;
                }
                if (m_state.spinShapeVoxel_) {
                    createVoxelPoolShape(
                        vec3(0.0f, 0.0f, 0.0f),
                        tc.type_,
                        tc.params_,
                        tc.color_,
                        tc.halfExtent_
                    );
                } else {
                    createSDFShape(vec3(0.0f, 0.0f, 0.0f), tc.type_, tc.params_, tc.color_);
                }
                IR_LOG_INFO(
                    "Spin-shape single fixture: {} ({})",
                    tc.label_,
                    m_state.spinShapeVoxel_ ? "voxel-pool" : "SDF"
                );
                break;
            }
        } else {
            IR_LOG_ERROR(
                "--spin-shape: unknown shape '{}' "
                "(box|sphere|cylinder|ellipsoid|cone|torus|wedge|curved_panel|figure)",
                m_state.spinShapeType_
            );
        }
        setupCanvasLighting();
        return;
    }

    for (int i = 0; i < kNumCases; ++i) {
        auto &tc = cases[i];
        float xPos = i * kSpacingX;

        IR_LOG_INFO("--- {} ---", tc.label_);

        const EntityId voxel = createVoxelPoolShape(
            vec3(xPos, 0.0f, 0.0f),
            tc.type_,
            tc.params_,
            tc.color_,
            tc.halfExtent_
        );

        const EntityId sdf =
            createSDFShape(vec3(xPos, kRowSeparationY, 0.0f), tc.type_, tc.params_, tc.color_);
        HoverHelp::set(voxel, "Compare this voxel shape with its SDF twin above.");
        HoverHelp::set(sdf, "Compare this SDF shape with its voxel twin below.");
        if (i == 0) {
            HoverHelp::setProbeTarget(sdf);
        }
    }

    // LOD demonstration. The engine LOD filter is an inclusive band
    // [lodMax_ .. lodMin_], so co-located variants with DISJOINT bands render
    // exclusively — exactly one per zoom, swapping in place instead of
    // stacking. Three variants with deliberately distinct silhouettes
    // (cube -> cone -> sphere) share one world position; as the camera zooms
    // in the silhouette visibly changes, the unambiguous "LOD is working"
    // signal the issue asks for. A single-LOD control shape beside the stack
    // stays constant at every zoom for comparison.
    //
    // Bands vs. zoom (computeLodLevel: zoom<2 -> LOD_4, <4 -> LOD_3, <8 ->
    // LOD_2, <16 -> LOD_1, >=16 -> LOD_0):
    //   coarse cube   band [LOD_3 .. LOD_4]  -> zoom 1..3
    //   mid    cone   band [LOD_1 .. LOD_2]  -> zoom 4..15
    //   fine   sphere band [LOD_0 .. LOD_0]  -> zoom >=16 (persists at 32/64)
    // The coarsest variant keeps lodMin_ = LOD_4 (persists at min zoom); the
    // finest keeps lodMax_ = LOD_0 (persists past its threshold).
    constexpr float kLodFixtureY = -16.0f;
    constexpr float kLodControlX = 14.0f;
    struct LodVariant {
        IRRender::ShapeType type_;
        vec4 params_;
        IRRender::LodLevel lodMin_; // coarsest tier (largest index) visible
        IRRender::LodLevel lodMax_; // finest tier (smallest index) visible
        Color color_;
        const char *label_;
    };
    const LodVariant lodStack[] = {
        {IRRender::ShapeType::BOX,
         vec4(8, 8, 8, 0),
         IRRender::LodLevel::LOD_4,
         IRRender::LodLevel::LOD_3,
         Color{80, 130, 240, 255},
         "coarse cube (zoom 1-3)"},
        {IRRender::ShapeType::CONE,
         vec4(5, 5, 11, 0),
         IRRender::LodLevel::LOD_2,
         IRRender::LodLevel::LOD_1,
         Color{80, 240, 100, 255},
         "mid cone (zoom 4-15)"},
        {IRRender::ShapeType::SPHERE,
         vec4(4, 4, 4, 0),
         IRRender::LodLevel::LOD_0,
         IRRender::LodLevel::LOD_0,
         Color{240, 80, 80, 255},
         "fine sphere (zoom >=16)"},
    };
    for (const auto &v : lodStack) {
        IR_LOG_INFO("--- LOD variant: {} ---", v.label_);
        C_ShapeDescriptor desc{v.type_, v.params_, v.color_};
        desc.lodMin_ = v.lodMin_;
        desc.lodMax_ = v.lodMax_;
        const EntityId variant =
            IREntity::createEntity(C_LocalTransform{vec3(0.0f, kLodFixtureY, 0.0f)}, desc);
        HoverHelp::set(
            variant,
            "Zoom in to see this detail stack change from cube to cone to sphere."
        );
    }

    // Single-LOD control: default band (always visible), constant across the
    // whole zoom range so the swapping stack reads against a fixed reference.
    {
        IR_LOG_INFO("--- LOD control: constant cylinder (all zooms) ---");
        C_ShapeDescriptor control{
            IRRender::ShapeType::CYLINDER,
            vec4(4, 4, 9, 0),
            Color{230, 200, 90, 255}
        };
        IREntity::createEntity(C_LocalTransform{vec3(kLodControlX, kLodFixtureY, 0.0f)}, control);
    }

    // Rotation test: SDF shapes with non-identity entity rotation,
    // paired with unrotated copies for visual comparison.
    constexpr float kRotFixtureY = -32.0f;
    constexpr float kRotPairSpacing = 14.0f;
    struct RotFixture {
        const char *label_;
        IRRender::ShapeType type_;
        vec4 params_;
        vec3 axis_;
        float angleDeg_;
        Color color_;
    };
    const RotFixture rotFixtures[] = {
        {"Box 45° Z",
         IRRender::ShapeType::BOX,
         vec4(7, 7, 7, 0),
         vec3(0, 0, 1),
         45.0f,
         Color{100, 200, 220, 255}},
        {"Cylinder 30° Z",
         IRRender::ShapeType::CYLINDER,
         vec4(3, 3, 7, 0),
         vec3(0, 0, 1),
         30.0f,
         Color{100, 220, 140, 255}},
        {"Ellipsoid 45° Y",
         IRRender::ShapeType::ELLIPSOID,
         vec4(8, 6, 4, 0),
         vec3(0, 1, 0),
         45.0f,
         Color{200, 130, 220, 255}},
        {"Cone 60° X",
         IRRender::ShapeType::CONE,
         vec4(4, 4, 8, 0),
         vec3(1, 0, 0),
         60.0f,
         Color{220, 140, 100, 255}},
    };
    constexpr int kNumRotFixtures = sizeof(rotFixtures) / sizeof(rotFixtures[0]);
    for (int i = 0; i < kNumRotFixtures; ++i) {
        const auto &rf = rotFixtures[i];
        float xBase = i * (kRotPairSpacing * 2.0f);
        float angleRad = IRMath::radians(rf.angleDeg_);
        vec4 rot = IRMath::quatAxisAngle(rf.axis_, angleRad);

        const EntityId upright =
            createSDFShape(vec3(xBase, kRotFixtureY, 0.0f), rf.type_, rf.params_, rf.color_);

        C_ShapeDescriptor desc{rf.type_, rf.params_, rf.color_};
        if (m_state.depthColor_)
            desc.flags_ |= IRRender::SHAPE_FLAG_DEPTH_COLOR;
        else if (m_state.checkerboard_)
            desc.flags_ |= IRRender::SHAPE_FLAG_CHECKERBOARD;
        const EntityId tilted = IREntity::createEntity(
            C_LocalTransform{vec3(xBase + kRotPairSpacing, kRotFixtureY, 0.0f), rot},
            desc
        );
        for (const auto member : {upright, tilted}) {
            HoverHelp::set(member, "Compare the upright shape with its rotated twin in this pair.");
        }
    }

    // Floor so AO / sun-shadow lighting has a surface to fall on. +Z is
    // downward in this iso convention, so shape bottoms sit at max +z ≈ 4
    // (sphere r4, cone h8); floor sits just below at z ≈ 5.
    constexpr float kFloorZ = 5.0f;

    IR_LOG_INFO("--- Floor ---");
    EntityId floorEntity = createSDFShape(
        vec3((kNumCases - 1) * kSpacingX * 0.5f, kRowSeparationY * 0.5f, kFloorZ),
        IRRender::ShapeType::BOX,
        vec4(kNumCases * kSpacingX + 16.0f, kRowSeparationY + 24.0f, 2.0f, 0.0f),
        Color{150, 150, 160, 255}
    );
    IREntity::setComponent(floorEntity, C_LightBlocker{false, false, 0.0f});

    HoverHelp::set(floorEntity, "The floor catches shadows from the shapes above it.");
    if (m_state.scene_ == Scene::GUI_TEST || m_state.scene_ == Scene::CONTINUOUS_ZOOM_GUI_TEST) {
        IRPrefab::Widget::defaultTheme().font_ = IRRender::kInvalidFontId;
        initHoverParityFixture(m_state);
    }
    if (m_state.scene_ == Scene::GUI_TEST) {
        initNativeWidgetFixture(m_state);
    }
    if (m_state.scene_ == Scene::CONTINUOUS_ZOOM_GUI_TEST) {
        initContinuousZoomGuiFixture(m_state);
    }

    setupCanvasLighting();

    // Emissive point light placed between the shape rows so its colored
    // falloff is visible across both the voxel-pool and SDF copies of the
    // nearby shapes. Cyan reads cleanly against the warm shape palette.
    if (!IREngine::args().getFlag("--no-local-lights")) {
        IREntity::createEntity(
            C_LocalTransform{vec3(40.0f, 6.0f, -2.0f)},
            C_LightSource{
                LightType::EMISSIVE,
                Color{80, 200, 255, 255},
                2.0f,
                static_cast<uint8_t>(30)
            }
        );
    }

    // --load-vxs: load a DENSE-mode .vxs file and place the voxel set at the
    // origin so it can be compared against the procedural shapes. A
    // `<base>_frame_<N>.vxs` path brings in every sibling frame; frame 0 seeds
    // the entity and the rest are kept for the playback swap.
    if (!m_state.loadVxsPath_.empty()) {
        // Decode, translate and validate EVERY frame into CPU-owned vectors
        // before any of them reaches a C_VoxelSetNew, then build exactly one
        // set — the one the entity takes ownership of.
        //
        // The ordering is load-bearing. By this point the render canvas exists,
        // so C_VoxelSetNew's dense ctor takes the pooled path and reserves a
        // canvas voxel-pool span; the span comes back only in onDestroy(), which
        // the ECS calls for a component an entity owns. There is no destructor,
        // so a per-frame local strands a whole frame's worth of pool slots for
        // the process lifetime — invisible in a capture, and it scales with
        // animation length until the pool runs out. Building the one set after
        // the loop is also what makes the refusal total: a malformed frame N
        // leaves no entity and no reservation.
        std::vector<std::vector<IRComponents::C_Voxel>> frames;
        ivec3 frameBoundsMin{0};
        ivec3 frameBoundsMax{0};
        float framesFps = m_state.vxsFps_;
        bool loadFailed = false;

        // Pool high-water mark, sampled either side of the load so the run log
        // states how many slots the whole set actually reserved. Zero when the
        // canvas has no pool component.
        const auto poolLiveVoxelCount = []() -> int {
            const IREntity::EntityId canvas = IRPrefab::VoxelPool::activeCanvasEntityOrNull();
            if (canvas == IREntity::kNullEntity)
                return 0;
            auto pool = IREntity::getComponentOptional<IRComponents::C_VoxelPool>(canvas);
            return pool ? pool.value()->getLiveVoxelCount() : 0;
        };
        const int poolLiveBefore = poolLiveVoxelCount();

        // The asset loader enumerates the frame set and refuses it whole when a
        // frame's records or bounds disagree with frame 0, so every frame here
        // decodes to frame 0's extent and the playback swap is a plain copy.
        auto loaded = IRAsset::loadDenseVoxelFrames(m_state.loadVxsPath_);
        if (!loaded.ok()) {
            IR_LOG_ERROR("--load-vxs: {}", loaded.status_.message_);
            loadFailed = true;
        } else {
            const IRAsset::DenseVoxelSet &frame0 = loaded.value_.front();
            frameBoundsMin = frame0.boundsMin_;
            frameBoundsMax = frame0.boundsMax_;
            // Frame 0's META carries the animation's playback rate.
            for (const IRAsset::MetaEntry &entry : frame0.meta_) {
                // A hand-edited or foreign file can carry anything here, and a
                // throw would take down a demo run over a playback rate — keep
                // the editor's default instead.
                if (entry.key_ != "fps")
                    continue;
                const float fps = std::strtof(entry.value_.c_str(), nullptr);
                if (fps >= kVxsMinFps && fps <= kVxsMaxFps) {
                    framesFps = fps;
                } else {
                    IR_LOG_WARN(
                        "--load-vxs: '{}' has fps '{}' outside [{}, {}]; keeping {} FPS",
                        m_state.loadVxsPath_,
                        entry.value_,
                        kVxsMinFps,
                        kVxsMaxFps,
                        framesFps
                    );
                }
            }
            frames.reserve(loaded.value_.size());
            for (const IRAsset::DenseVoxelSet &dense : loaded.value_)
                frames.push_back(IRPrefab::DenseVoxel::toVoxels(dense));
        }

        if (!loadFailed) {
            m_state.vxsFps_ = framesFps;
            m_state.vxsEntity_ = IREntity::createEntity(
                C_LocalTransform{vec3(-20.0f, -8.0f, 0.0f)},
                IRComponents::C_VoxelSetNew{
                    frameBoundsMin,
                    frameBoundsMax,
                    std::span<const IRComponents::C_Voxel>{frames.front()}
                }
            );
            m_state.vxsFrames_ = std::move(frames);
        }

        // Refusing the set has to be total. Checking the entity before the pool
        // count means a regression that moves entity creation back inside the
        // loop reports the live entity rather than the pool-count symptom it
        // also produces.
        if (loadFailed) {
            m_state.vxsFrames_.clear();
            IR_ASSERT(
                m_state.vxsEntity_ == IREntity::kNullEntity,
                "--load-vxs refused '{}' but left voxel-set entity {} live",
                m_state.loadVxsPath_,
                m_state.vxsEntity_
            );
        }

        // One frame's worth of slots for the whole set, however many frames it
        // has — and nothing at all when the set was refused. Compared with `<=`
        // because the pool hands a recycled free span back without moving the
        // high-water mark, so the delta can only under-report a reservation,
        // never invent one: the bound fails on exactly the leak it guards and
        // has no false-positive branch.
        const std::size_t expectedVoxels =
            m_state.vxsFrames_.empty() ? 0u : m_state.vxsFrames_.front().size();
        const int poolReserved = poolLiveVoxelCount() - poolLiveBefore;
        IR_ASSERT(
            poolReserved <= static_cast<int>(expectedVoxels),
            "--load-vxs reserved {} pool voxels for {} frame(s); one entity-owned set is {}",
            poolReserved,
            m_state.vxsFrames_.size(),
            expectedVoxels
        );

        if (!loadFailed) {
            IR_LOG_INFO(
                "--load-vxs: loaded '{}' -> entity {} ({} voxels, {} frame(s) at {} FPS, {} pool "
                "voxels reserved)",
                m_state.loadVxsPath_,
                m_state.vxsEntity_,
                expectedVoxels,
                m_state.vxsFrames_.size(),
                m_state.vxsFps_,
                poolReserved
            );
            if (m_state.vxsFrame_ >= 0)
                showVxsFrame(m_state.vxsFrame_);
        }
    }

    if (m_state.skinSmoke_) {
        IR_LOG_INFO("--- Skinned voxel bone->slot smoke (#1605) ---");
        createSkinnedVoxelSmoke();
    }
}

} // namespace IRShapeDebug
