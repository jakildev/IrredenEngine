#include "ceiling.hpp"
#include "scenes.hpp"

#include <irreden/ir_engine.hpp>
#include <irreden/ir_entity.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_render.hpp>

#include <irreden/common/components/component_rotation_mode.hpp>
#include <irreden/entity/components/component_local_transform.hpp>
#include <irreden/render/components/component_canvas_fog_of_war.hpp>
#include <irreden/render/components/component_entity_canvas.hpp>
#include <irreden/render/components/component_fog_exempt.hpp>
#include <irreden/render/components/component_fog_field.hpp>
#include <irreden/render/components/component_light_blocker.hpp>
#include <irreden/render/entity_canvas.hpp>
#include <irreden/render/fog_of_war.hpp>
#include <irreden/render/hover_help.hpp>
#include <irreden/render/presentation.hpp>
#include <irreden/voxel/components/component_joint.hpp>
#include <irreden/voxel/components/component_shape_descriptor.hpp>
#include <irreden/voxel/components/component_skeleton.hpp>
#include <irreden/voxel/components/component_voxel_set.hpp>

#include <cstdint>

using namespace IRComponents;
using IRMath::Color;
using IRMath::vec3;
using IRMath::vec4;

// Spawn one SDF shape at a ground-plane position. +Z is downward in this iso
// convention, so a shape of half-height h has its base at z ≈ +h and the floor
// sits just beyond.
IREntity::EntityId createShape(vec3 position, IRRender::ShapeType type, vec4 params, Color color) {
    return IREntity::createEntity(
        C_LocalTransform{position},
        C_ShapeDescriptor{type, params, color}
    );
}

// Terrain-tier SDF: tagged FIELD so shape adoption, once it lands, never
// turns it into a BODY.
IREntity::EntityId
createFieldShape(vec3 position, IRRender::ShapeType type, vec4 params, Color color) {
    return IREntity::createEntity(
        C_LocalTransform{position},
        C_ShapeDescriptor{type, params, color},
        C_FogField{}
    );
}

namespace FogDemo {

// Three shots straddling the fog boundary at increasing magnification. All at
// the origin so the visible→explored→unexplored rings stay centered; the
// climbing zoom samples the per-state transitions at multiple pixel scales.
const IRVideo::AutoScreenshotShot kShots[] = {
    {2.0f, IRMath::vec2(0, 0), 0.0f, "fog_zoom2_origin"},
    {4.0f, IRMath::vec2(0, 0), 0.0f, "fog_zoom4_origin"},
    {8.0f, IRMath::vec2(0, 0), 0.0f, "fog_zoom8_origin"},
};

// The cross-section scenes' shared VOXEL ground slab. centerAroundOrigin
// places the default 60×60×3 cells at [-29,30]²×[4,6], so the radius-9 vision disc is
// fully interior and the whole cut arc runs through pool voxels the occlusion
// bitfield knows — an off-origin slab covers only part of the arc and the
// uncovered segments cut to black.
IREntity::EntityId createEdgeGroundSlab(IRMath::ivec2 footprint) {
    return IREntity::createEntity(
        C_LocalTransform{vec3(0.0f, 0.0f, 5.0f)},
        C_VoxelSetNew{IRMath::ivec3{footprint, 3}, Color{90, 100, 120, 255}, true},
        C_FogField{}
    );
}

void initSceneEntities(State &demo) {
    // A wide thin floor so the fog mask has a continuous surface that fades
    // visible → explored → unexplored across the screen. Centered on origin.
    // The cross-section scenes (--edge-zoom / --edge-smooth / --edge-sdf-blocker
    // / --detached-edge) skip it and bring their own VOXEL ground slab instead:
    // the analytic fog cut decides solid-vs-air from the light-occlusion
    // VOXEL bitfield, which SDF geometry never enters, so an SDF surface
    // straddling the disc renders the cut band BLACK along whatever arc segments
    // cross it (the two-black-bands artifact) instead of capping with the toned
    // cut colour.
    const bool occlusionScene = demo.occlusion_.scene_ != OcclusionScene::NONE;
    const bool windowScene = demo.worldPan_.enabled_ || demo.depthSlab_.enabled_ ||
                             demo.exploredDecay_.enabled_ || demo.channel_.enabled_;
    if (!occlusionScene && !windowScene && !demo.entityReveal_.enabled_ &&
        !demo.ceiling_.treatment_ && !demo.edge_.zoom_ && !demo.edge_.smooth_ &&
        !demo.edge_.sdfBlocker_ && !demo.detached_.edge_ && !demo.edge_.zCost_ &&
        !demo.edge_.zCostAsym_ && !demo.edge_.zCostCeiling_) {
        const IREntity::EntityId floor = createFieldShape(
            vec3(0.0f, 0.0f, kFloorZ),
            IRRender::ShapeType::BOX,
            vec4(kFloorSize, kFloorSize, kFloorThickness, 0.0f),
            Color{150, 150, 160, 255}
        );
        IRPrefab::HoverHelp::set(
            floor,
            "Ground: the observer walks here when you send it. Ground it leaves dims but stays "
            "mapped."
        );
    }

    // The default scene dresses the floor with SDF primitives
    // and the column-cull pillar canary. --player-walk / --edge-zoom /
    // --edge-smooth / --detached-edge skip ALL of them: each wants a clean floor so
    // its own content (the gliding disc + marker / the boundary-straddling voxel
    // objects) reads clearly without the tall shapes' iso-projected tops poking
    // through the disc.
    if (!occlusionScene && !windowScene && !demo.manySources_.enabled_ &&
        !demo.entityReveal_.enabled_ && !demo.ceiling_.treatment_ && !demo.playerWalk_.enabled_ &&
        !demo.edge_.zoom_ && !demo.edge_.smooth_ && !demo.edge_.sdfBlocker_ &&
        !demo.detached_.edge_ && !demo.edge_.zCost_ && !demo.edge_.zCostAsym_ &&
        !demo.edge_.zCostCeiling_) {
        // Only the default scene opens on this pose. A rotated shot pivots on the
        // surface drawn at screen centre before it, so a starting zoom applied to a
        // fixture scene would shift that scene's first rotated capture.
        IRPrefab::Presentation::applyDefaultView(kShots[0]);

        // A few simple SDF primitives sitting on the floor inside the visible
        // circle, so the bright (visible) region has recognizable content.
        const IREntity::EntityId block = createShape(
            vec3(0.0f, 0.0f, 0.0f),
            IRRender::ShapeType::BOX,
            vec4(7, 7, 7, 0),
            Color{100, 200, 220, 255}
        );
        IRPrefab::HoverHelp::set(
            block,
            "Block: things standing on the ground show only while in sight."
        );
        IRPrefab::HoverHelp::setProbeTarget(block);
        const IREntity::EntityId sphere = createShape(
            vec3(-12.0f, 8.0f, 0.0f),
            IRRender::ShapeType::SPHERE,
            vec4(4, 4, 4, 0),
            Color{220, 180, 100, 255}
        );
        IRPrefab::HoverHelp::set(sphere, "Sphere: hidden until the vision circle reaches it.");
        const IREntity::EntityId cylinder = createShape(
            vec3(12.0f, -8.0f, 0.0f),
            IRRender::ShapeType::CYLINDER,
            vec4(3, 3, 7, 0),
            Color{100, 220, 140, 255}
        );
        IRPrefab::HoverHelp::set(cylinder, "Cylinder: hidden again once the observer walks away.");
        const IREntity::EntityId cone = createShape(
            vec3(10.0f, 10.0f, 0.0f),
            IRRender::ShapeType::CONE,
            vec4(4, 4, 8, 0),
            Color{220, 140, 100, 255}
        );
        IRPrefab::HoverHelp::set(cone, "Cone: raise the vision radius to see it from farther off.");

        // Column-cull regression canary: a TALL voxel pillar standing on an
        // UNEXPLORED column (XY = (-22,-22), Euclidean distance ~31 > the reveal+band
        // radius of 26). It is a voxel set (not an SDF shape) so it travels the
        // voxel-pool path — VOXEL_TO_TRIXEL_STAGE_1 → c_voxel_visibility_compact —
        // which is exactly where the cull removes unexplored-column voxels.
        //
        // -X-Y projects DOWN-screen in this iso (the +X+Y cone sits at the top of
        // the disk), so the pillar's base sits below the bright disk and its 44-tall
        // extent projects its top straight up OVER the visible disk. Without the
        // cull the whole pillar would rasterize and FOG_TO_TRIXEL would hard-black
        // every pixel (its column is unexplored), painting a black silhouette
        // across the lit disk. With the cull the pillar's voxels never
        // rasterize, so the disk stays clean.
        //
        // The canary is therefore a NEGATIVE one: in the fixed state the pillar is
        // invisible and the zoom-2 disk is unmarred; if the cull regresses, the
        // black silhouette reappears over the disk and the shot diff catches it.
        IREntity::createEntity(
            C_LocalTransform{vec3(-22.0f, -22.0f, -19.0f)},
            C_VoxelSetNew{IRMath::ivec3{5, 5, 44}, Color{220, 70, 200, 255}, true},
            C_FogField{}
        );
    }

    const IREntity::EntityId mainCanvas = IRRender::getActiveCanvasEntity();
    IRPrefab::Fog::attachToCanvas(mainCanvas);
    if (demo.luaProbe_.selftest_) {
        demo.luaProbe_.probeEntity_ = IREntity::createEntity(
            C_LocalTransform{vec3(0.0f, 0.0f, 4.0f)},
            C_VoxelSetNew{IRMath::ivec3{1, 1, 1}, Color{255, 255, 255, 255}, true}
        );
        IREngine::getWorld().runScript(
            IREngine::resolveScriptPath("fog_binding_cap_selftest.lua").c_str()
        );
    }

    // High, slightly off-axis sun so each shape casts a visible shadow.
    IRRender::setSunDirection(vec3(0.35f, 0.85f, -0.4f));
    // The BOUNDARY scenes (--edge-zoom / --edge-smooth / --edge-sdf-blocker /
    // --detached-edge) override to a STRAIGHT-DOWN sun. Their render-verify refs
    // exist to inspect the fog reveal boundary, and an angled sun drives shadow
    // TERMINATORS across the exact band under test — the pillar's terminator
    // crossing the slab-top fog arc composites into a kinked dark curve that
    // reads as a fog artifact (a "sharp turn" that appears to connect the
    // elevated face's fade to the floor rim at the wrong height).
    // --edge-sdf-blocker especially: the blocker box's -Y cut
    // face IS the band under test, so an angled sun's terminator across it would
    // masquerade as a cut defect. Fog x shadow composition stays covered by the
    // default grid scene's refs, which keep the angled sun.
    if (occlusionScene || windowScene || demo.manySources_.enabled_ ||
        demo.entityReveal_.enabled_ || (demo.ceiling_.treatment_ && !demo.ceiling_.shadow_) ||
        demo.edge_.zoom_ || demo.edge_.smooth_ || demo.edge_.sdfBlocker_ || demo.detached_.edge_ ||
        demo.edge_.zCost_ || demo.edge_.zCostAsym_ || demo.edge_.zCostCeiling_) {
        IRRender::setSunDirection(vec3(0.0f, 0.0f, -1.0f));
    }
    if (demo.misc_.fogDebugColor_) {
        IRPrefab::Fog::setUnexploredColor(kFogDebugUnexploredColor);
    }

    if (demo.luaProbe_.selftest_) {
        return;
    }
    if (demo.worldPan_.enabled_) {
        initWorldPanScene(demo);
        return;
    }
    if (demo.depthSlab_.enabled_) {
        initDepthSlabScene(demo);
        return;
    }
    if (demo.exploredDecay_.enabled_) {
        FogDemo::initExploredDecayScene(demo);
        return;
    }
    if (demo.channel_.enabled_) {
        initChannelProbeScene(demo);
        return;
    }
    if (demo.manySources_.enabled_) {
        initManySourcesScene(demo);
        return;
    }
    if (occlusionScene) {
        FogDemo::initOcclusionScene(demo);
        return;
    }
    if (demo.ceiling_.treatment_) {
        initCeilingTreatmentScene(demo);
        return;
    }

    if (demo.entityReveal_.enabled_) {
        if (demo.ghostPolicy_.enabled_) {
            IRPrefab::Fog::setVisionCircle(
                0.0f,
                0.0f,
                20.0f,
                kFogVisionEdgeDefault,
                kEdgeZCostObserverZ,
                0.0f,
                0.0f,
                0.0f
            );
            IREntity::createEntity(
                C_LocalTransform{vec3(10.0f, 0.0f, 5.0f)},
                C_VoxelSetNew{IRMath::ivec3{72, 44, 1}, Color{70, 78, 92, 255}, true},
                C_FogField{}
            );

            const auto registerBody = [&demo](
                                          GhostPolicyRoute route,
                                          IREntity::EntityId entity,
                                          IREntity::EntityId carrier,
                                          bool ghost
                                      ) {
                IRPrefab::Fog::setEntityRevealGoverned(entity);
                IRPrefab::Fog::setHiddenPolicy(
                    entity,
                    ghost ? FogHiddenPolicy::GHOST : FogHiddenPolicy::HIDE
                );
                IREntity::setComponent(entity, C_GhostPolicyMover{});
                demo.ghostPolicy_.probeSubjects_.push_back(
                    GhostPolicyProbeSubject{route, entity, carrier, ghost}
                );
            };
            const auto createRigid = [&](vec3 pos, Color color, bool ghost) {
                const IREntity::EntityId entity = IREntity::createEntity(
                    C_LocalTransform{pos},
                    C_VoxelSetNew{IRMath::ivec3{4, 4, 8}, color, IRComponents::EntityAnchor::GROUND}
                );
                registerBody(GhostPolicyRoute::RIGID, entity, entity, ghost);
            };
            const auto createShapeBody = [&](vec3 pos, Color color, bool ghost) {
                const IREntity::EntityId entity = IREntity::createEntity(
                    C_LocalTransform{pos - vec3(0.0f, 0.0f, 4.5f)},
                    C_ShapeDescriptor{IRRender::ShapeType::BOX, vec4(4.0f, 4.0f, 8.0f, 0.0f), color}
                );
                registerBody(GhostPolicyRoute::SHAPE, entity, entity, ghost);
            };
            const auto createSkinned = [&](vec3 pos, Color color, bool ghost) {
                const IREntity::EntityId root = IREntity::createEntity(
                    C_LocalTransform{pos},
                    C_VoxelSetNew{IRMath::ivec3{9, 3, 3}, color, true}
                );
                auto &voxels = IREntity::getComponent<C_VoxelSetNew>(root);
                voxels.editVoxels([](int, C_Voxel &voxel, vec3 localPos) {
                    voxel.bone_id_ = localPos.x < 0.0f ? 0 : 1;
                });
                const IREntity::EntityId jointRoot =
                    IREntity::createEntity(C_Joint{}, C_LocalTransform{vec3(-4.0f, 0.0f, 0.0f)});
                IREntity::setParent(jointRoot, root);
                const IREntity::EntityId elbow = IREntity::createEntity(
                    C_Joint{},
                    C_LocalTransform{vec3(4.0f, 0.0f, 0.0f)},
                    C_GhostPolicyElbow{}
                );
                IREntity::setParent(elbow, jointRoot);
                C_Skeleton skeleton;
                skeleton.joints_ = {jointRoot, elbow};
                skeleton.bindPose_ = {
                    IRMath::SQT{vec3(1.0f), vec4(0.0f, 0.0f, 0.0f, 1.0f), vec3(-4.0f, 0.0f, 0.0f)},
                    IRMath::SQT{vec3(1.0f), vec4(0.0f, 0.0f, 0.0f, 1.0f), vec3(0.0f, 0.0f, 0.0f)},
                };
                IREntity::setComponent(root, skeleton);
                registerBody(GhostPolicyRoute::SKINNED, root, root, ghost);
            };
            const auto createCanvas = [&](vec3 pos, Color color, bool ghost) {
                C_EntityCanvas canvas = IRPrefab::EntityCanvas::createWithVoxelPool(
                    ghost ? "fog_ghost_canvas" : "fog_hide_canvas",
                    IRMath::ivec2{96, 96},
                    IRMath::ivec3{12, 12, 12}
                );
                const IREntity::EntityId carrier = IREntity::createEntity(
                    C_LocalTransform{vec3(0.0f)},
                    C_VoxelSetNew{IRMath::ivec3{6, 4, 4}, color, true, canvas.canvasEntity_},
                    C_FogField{}
                );
                const IREntity::EntityId owner = IREntity::createEntity(
                    C_LocalTransform{pos},
                    C_RotationMode{RotationMode::DETACHED_REVOXELIZE},
                    canvas
                );
                registerBody(GhostPolicyRoute::CANVAS, owner, carrier, ghost);
            };

            createRigid(vec3(-4.0f, -12.0f, 4.0f), Color{75, 205, 245, 255}, true);
            createRigid(vec3(-1.0f, -12.0f, 4.0f), Color{245, 145, 75, 255}, false);
            createSkinned(vec3(-4.0f, -4.0f, 1.0f), Color{225, 120, 195, 255}, true);
            createSkinned(vec3(-1.0f, -4.0f, 1.0f), Color{245, 185, 75, 255}, false);
            createShapeBody(vec3(-4.0f, 4.0f, 4.0f), Color{110, 230, 145, 255}, true);
            createShapeBody(vec3(-1.0f, 4.0f, 4.0f), Color{235, 220, 90, 255}, false);
            createCanvas(vec3(-4.0f, 12.0f, 3.0f), Color{255, 255, 255, 255}, true);
            createCanvas(vec3(-1.0f, 12.0f, 3.0f), Color{245, 120, 115, 255}, false);
            return;
        }

        IRPrefab::Fog::setVisionCircle(
            0.0f,
            0.0f,
            kEntityRevealRadius,
            demo.entityReveal_.softEdge_ ? kEntityRevealSoftEdge : kFogVisionEdgeDefault,
            kEdgeZCostObserverZ,
            kEdgeZCostCeilingUpCost,
            IRComponents::kFogVisionZCostMirrorUp,
            kEdgeZCostCeilingFreeBand
        );
        const IREntity::EntityId slab = createEdgeGroundSlab();

        const auto rowPos = [](int slot, float z) {
            const float offset = -7.0f + kEntityRevealSpacing * static_cast<float>(slot);
            return vec3(offset, -offset, z);
        };
        const auto createPillar = [](vec3 pos, Color color, int footprint = 4, auto... tags) {
            return IREntity::createEntity(
                C_LocalTransform{pos},
                C_VoxelSetNew{
                    IRMath::ivec3{footprint, footprint, kEntityRevealBodyHeight},
                    color,
                    IRComponents::EntityAnchor::GROUND
                },
                tags...
            );
        };
        const auto probe = [&demo](const char *label, IREntity::EntityId entity) {
            demo.bodyProbe_.subjects_.push_back(BodyProbeSubject{label, entity});
            return entity;
        };
        // The FIELD slab spans the keep ring's outer boundary, where its
        // interior faces toward dropped columns are the cut faces the rule
        // still emits on this route.
        probe("ground_slab", slab);
        // The SDF twins span the pillars' z range: box params are full extents,
        // centred half a body height above the ground surface (+Z is down).
        const auto createBox = [](vec3 pos, Color color, std::uint32_t extraFlags, auto... tags) {
            C_ShapeDescriptor shape{
                IRRender::ShapeType::BOX,
                vec4(4.0f, 4.0f, static_cast<float>(kEntityRevealBodyHeight), 0.0f),
                color
            };
            shape.flags_ |= extraFlags;
            return IREntity::createEntity(
                C_LocalTransform{pos - vec3(0.0f, 0.0f, 0.5f * kEntityRevealBodyHeight + 0.5f)},
                shape,
                tags...
            );
        };

        probe("untagged_pillar", createPillar(rowPos(0, 4.0f), Color{245, 155, 75, 255}));
        demo.entityReveal_.probe_ =
            probe("governed_pillar", createPillar(rowPos(1, 4.0f), Color{80, 210, 245, 255}));
        IRPrefab::Fog::setEntityRevealGoverned(demo.entityReveal_.probe_);
        const IREntity::EntityId governedShape =
            probe("governed_box", createBox(rowPos(2, 4.0f), Color{120, 235, 140, 255}, 0u));
        IRPrefab::Fog::setEntityRevealGoverned(governedShape);
        probe("unflagged_box", createBox(rowPos(3, 5.0f), Color{235, 225, 110, 255}, 0u));
        const vec3 hiddenShapePos{18.0f, -18.0f, 4.0f};
        const IREntity::EntityId hiddenShape =
            probe("hidden_shape", createBox(hiddenShapePos, Color{235, 80, 170, 255}, 0u));
        IRPrefab::Fog::setEntityRevealGoverned(hiddenShape);
        probe(
            "field_shape_twin",
            createBox(hiddenShapePos, Color{245, 155, 75, 255}, 0u, C_FogField{})
        );
        const IREntity::EntityId authorHiddenShape =
            probe("author_hidden_shape", createBox(rowPos(1, 4.0f), Color{255, 255, 255, 255}, 0u));
        IREntity::getComponent<C_ShapeDescriptor>(authorHiddenShape).flags_ &=
            ~IRRender::SHAPE_FLAG_VISIBLE;
        // A 6-wide body with its anchor ~19.1 from the observer and its outer
        // corner ~23.3: the anchor reveals the body, and as a BODY its outer
        // columns past the radius-20 rim render at the same factor.
        IRPrefab::Fog::setEntityRevealGoverned(probe(
            "rim_pillar",
            createPillar(rowPos(4, 4.0f) + vec3(0.5f, -0.5f, 0.0f), Color{190, 140, 245, 255}, 6)
        ));
        // Governed but outside every circle: its anchor never reveals, so the
        // whole body stays hidden. Voxels appended to a governed set after
        // setEntityRevealGoverned would not inherit the tag.
        IRPrefab::Fog::setEntityRevealGoverned(probe(
            "governed_outside_pillar",
            createPillar(vec3(18.0f, 18.0f, 4.0f), Color{235, 80, 170, 255})
        ));
        // The FIELD control on the other side of the row: anchor ~19.8 from
        // the observer with its outer columns up to ~2.6 units past the
        // radius-20 rim, tagged FIELD, so the same frame shows per-sample
        // paint above the ceiling and cut faces where its kept columns face
        // its dropped ones, beside the uniform bodies.
        probe(
            "field_column",
            createPillar(
                rowPos(-1, 4.0f) + vec3(-2.0f, 2.0f, 0.0f),
                Color{245, 155, 75, 255},
                4,
                C_FogField{}
            )
        );
        // EXEMPT at construction and outside every circle, up-screen of the
        // row: the marker route renders it whole where a BODY stays hidden.
        probe(
            "exempt_pillar",
            createPillar(vec3(-12.0f, 24.0f, 4.0f), Color{120, 235, 140, 255}, 4, C_FogExempt{})
        );
        probe(
            "exempt_shape",
            createBox(vec3(-15.0f, 15.0f, 4.0f), Color{110, 235, 155, 255}, 0u, C_FogExempt{})
        );
        probe(
            "field_shape_outside",
            createBox(vec3(15.0f, 15.0f, 4.0f), Color{245, 155, 75, 255}, 0u, C_FogField{})
        );
        // Stage 1 keeps kFogHiddenKeepCells fog-hidden columns past the rim
        // for the fog pass to paint, so a cut face toward a kept column sits
        // behind that column and never reaches the id texture. Cut-face
        // texels appear only where the drop removes the neighbour: a short
        // FIELD column straddling radius + keep ring, down-screen of the row
        // and painted the unexplored colour, is the probe body for them.
        probe(
            "field_drop_column",
            IREntity::createEntity(
                C_LocalTransform{vec3(4.0f, -28.0f, 4.0f)},
                C_VoxelSetNew{
                    IRMath::ivec3{4, 4, kEntityRevealDropColumnHeight},
                    Color{245, 155, 75, 255},
                    IRComponents::EntityAnchor::GROUND
                },
                C_FogField{}
            )
        );
        return;
    }

    // --player-walk: spawn the moving "player" marker — a bright vertical pillar
    // that reads clearly above the floor as it walks. The per-frame walk hook
    // repositions it + re-points its analytic vision circle each tick. The grid
    // stays all-unexplored, so only the disc tracking the player reveals the
    // floor + the low landmarks it sweeps over — the cleanest read of a crisp
    // edge tracking a smoothly-moving entity.
    if (demo.playerWalk_.enabled_) {
        // Flat colored floor tiles in the player's FORWARD path (the walk runs
        // toward +X). The smoothly-advancing leading edge sweeps over them one by
        // one, slicing each into a growing crescent before fully revealing it: the
        // center tile is lit from the first frame for stable content, the +X tiles
        // reveal mid- and late-walk. Placed ahead (never behind) so each only
        // ever reveals — the trailing edge re-hiding a tile's floor footprint
        // produces a lighting seam we don't want competing with the reveal. Flat-
        // on-the-floor (not floating) so they neither occlude floor behind them
        // nor cast offset shadows; the disc edge is the only thing shaping them.
        // A partial crescent is impossible for a cell-snapped grid reveal — that
        // plus the smoothly-sliding edge is the shape+movement fidelity proof.
        constexpr float kTileZ = 2.7f; // flush on the floor surface (top at z≈3)
        createShape(
            vec3(2.0f, 4.0f, kTileZ),
            IRRender::ShapeType::CYLINDER,
            vec4(2.0f, 2.0f, 0.3f, 0.0f),
            Color{110, 150, 230, 255}
        );
        createShape(
            vec3(7.0f, -2.0f, kTileZ),
            IRRender::ShapeType::CYLINDER,
            vec4(2.5f, 2.5f, 0.3f, 0.0f),
            Color{90, 210, 130, 255}
        );
        createShape(
            vec3(10.0f, 2.0f, kTileZ),
            IRRender::ShapeType::CYLINDER,
            vec4(2.5f, 2.5f, 0.3f, 0.0f),
            Color{220, 180, 90, 255}
        );

        spawnObserver(demo, kWalkStart);
        return;
    }

    // --edge-zoom (filled cross-section) and --edge-smooth
    // (Mode B): a STATIC analytic vision circle at the origin with VOXEL objects
    // straddling its boundary. Set once here — nothing re-clears it, so it persists
    // across warmup/settle/capture — and leave the grid all-unexplored so ONLY the
    // disc reveals. Validates the cut-face cross-section: the hidden half of each
    // object is dropped (own-column clip) and the revealed half caps with a
    // FILLED interior wall (cut face) wherever a revealed boundary voxel faces
    // a fog-hidden neighbor column — no see-through hole, no black wedge. Cut faces
    // appear only on CAMERA-VISIBLE cut surfaces (cardinal yaw 0 sees -X/-Y/-Z), so
    // the green slab's -X cut shows its wall while the pillars' +X/+Y cuts fall on
    // back faces and read as a clean end.
    if (demo.edge_.zoom_ || demo.edge_.smooth_ || demo.edge_.sdfBlocker_) {
        // --edge-zoom / --edge-sdf-blocker are the hard-disc binary cut (Mode A,
        // edgeSoftness 0); --edge-smooth uses a wide soft band (Mode B)
        // over the IDENTICAL geometry so the cut wall follows the analytic disc
        // instead of stair-stepping at the column boundary. The soft band is the
        // only difference among the voxel objects.
        const float edge = demo.edge_.smooth_ ? kEdgeSmoothEdge : kFogVisionEdgeDefault;
        IRPrefab::Fog::setVisionCircle(0.0f, 0.0f, kEdgeVisionRadius, edge);

        // The ground slab's cut EDGE — the vertical rim where the disc crosses
        // it, camera-visible all around the near side — is the headline test
        // for the per-pixel silhouette: the boundary cells are kept and
        // FOG_TO_TRIXEL trims the rim to the smooth analytic disc, matching the
        // slab's top face at game resolution.
        createEdgeGroundSlab();

        // Tall voxel pillar straddling the +X boundary: columns x∈[7,11] cross
        // the radius-9 disc, so its near half renders and its far half is dropped.
        // The cut is on the +X face (toward the hidden far columns), which is a
        // BACK face at cardinal yaw 0 — so the revealed half reads as a clean end
        // (no hole), and the cut wall itself would show after a +90°/180° yaw.
        // Iso +Z is downward, so center it below the floor surface to stand it up
        // on the floor (base near z≈4, top up-screen).
        IREntity::createEntity(
            C_LocalTransform{vec3(9.0f, 0.0f, -6.0f)},
            C_VoxelSetNew{IRMath::ivec3{4, 4, 20}, Color{120, 200, 240, 255}, true},
            C_FogField{}
        );
        // A second pillar straddling the +Y boundary (up-screen side), a cut
        // angle the iso projection lays out differently from the +X pillar (also
        // a back-face cut at yaw 0).
        IREntity::createEntity(
            C_LocalTransform{vec3(0.0f, 9.0f, -6.0f)},
            C_VoxelSetNew{IRMath::ivec3{4, 4, 20}, Color{240, 160, 90, 255}, true},
            C_FogField{}
        );
        // Low wide voxel slab straddling the -X boundary: columns x∈[-16,-2], so
        // the revealed boundary voxels face hidden columns across their -X face —
        // which IS camera-visible at yaw 0. This is the headline cut-face test:
        // its -X interior wall fills the cut instead of leaving a see-through hole.
        IREntity::createEntity(
            C_LocalTransform{vec3(-9.0f, 0.0f, 2.0f)},
            C_VoxelSetNew{IRMath::ivec3{14, 6, 3}, Color{130, 230, 150, 255}, true},
            C_FogField{}
        );

        // --edge-sdf-blocker: one SDF BOX (C_ShapeDescriptor, NOT a voxel
        // set) carrying C_LightBlocker{blocksLOS_=true}, standing on the floor and
        // straddling the -Y disc arc — an arc the voxel objects above leave clear.
        // It is an SDF, so its matter lives only in the light-occlusion blocker
        // bitfield, never the voxel-existence bitfield. The geometric cut cap
        // is content-independent: the box's rendered surface caps at the
        // disc boundary regardless of any bitfield, so its fog-hidden -Y half fills
        // with the toned cut wall like the -X voxel slab. The C_LightBlocker is
        // retained so this stays the enabled-path proof that a blocksLOS_ SDF is
        // not special-cased out of the cut. castsShadow_=false keeps the test to
        // the cut (no floor shadow competing with the ROI crop). Gated to
        // --edge-sdf-blocker ONLY so the --edge-zoom / --edge-smooth refs stay
        // byte-identical (no new geometry in those scenes).
        if (demo.edge_.sdfBlocker_) {
            const IREntity::EntityId blocker = IREntity::createEntity(
                C_LocalTransform{kSdfBlockerCenter},
                C_ShapeDescriptor{
                    IRRender::ShapeType::BOX,
                    kSdfBlockerHalfExtents,
                    kSdfBlockerColor
                },
                C_FogField{}
            );
            IREntity::setComponent(blocker, C_LightBlocker{true, false, 1.0f});
        }
        return;
    }

    // --detached-edge: the SAME static origin vision circle, but
    // the boundary-straddling object is a WORLD-PLACED DETACHED_REVOXELIZE solid on
    // its OWN canvas + pool — a canvas that carries no fog of its own. The
    // cross-section it shows is proof the WORLD fog + observers thread into the
    // detached STAGE_1/2 dispatch and each voxel's world column is recovered from
    // worldCellOffset. Mirrors the GRID green slab's headline -X cut (camera-visible
    // at yaw 0) so the two scenes read against the same floor edge.
    if (demo.detached_.edge_) {
        const float visionSoftness = demo.detached_.body_ && demo.entityReveal_.softEdge_
                                         ? kEntityRevealSoftEdge
                                         : kFogVisionEdgeDefault;
        IRPrefab::Fog::setVisionCircle(0.0f, 0.0f, kDetachedVisionRadius, visionSoftness);
        const float ownerX =
            (demo.detached_.bodyHidden_ || demo.detached_.exempt_ || demo.detached_.fieldHidden_)
                ? -10.0f
                : (demo.detached_.body_ && demo.entityReveal_.softEdge_ ? -8.25f : -9.0f);
        const float solidLocalX = -9.0f - ownerX;

        // The same ground slab as the GRID twin, created before the detached
        // canvas so it allocates from the MAIN canvas pool.
        createEdgeGroundSlab();

        // The solid lives in MODEL space centered on its pool (origin); the
        // entity's world position is its CENTER (-9 on X), shifting its world
        // columns to x∈[-17,-1]. With the radius-9 disc the x<-9 half is fog-hidden
        // (own-column drop) and the revealed boundary voxels face hidden columns
        // across their -X face (camera-visible at yaw 0) → a FILLED interior cut
        // wall, exactly like the GRID twin (no see-through hole, no black wedge).
        // World-placed (the engine default) — NOT screen-locked — so
        // PROPAGATE_CANVAS_ROTATION publishes worldCellOffset/worldPlaced and the
        // detached STAGE_1/2 dispatch world-receives the fog. createWithVoxelPool
        // also attaches the AO/lighting-behavior archetype pair by default for a
        // non-screen-locked canvas.
        C_EntityCanvas canvas = IRPrefab::EntityCanvas::createWithVoxelPool(
            "fog_detached_solid",
            kDetachedCanvasSize,
            kDetachedPoolSize
        );
        if (!demo.detached_.bodyNoSolid_) {
            IREntity::createEntity(
                C_LocalTransform{vec3(solidLocalX, 0.0f, 0.0f)},
                C_VoxelSetNew{
                    kDetachedSolidSize,
                    Color{130, 230, 150, 255},
                    true,
                    canvas.canvasEntity_
                },
                C_FogField{}
            );
        }
        // Identity rotation keeps the re-voxelize raster on its deterministic SOURCE
        // path (a spinning solid round-to-cell speckles); the cut-face code
        // is rotation-agnostic, so this static pose proves the world-column recovery.
        if (demo.detached_.exempt_) {
            demo.detached_.canvasOwner_ = IREntity::createEntity(
                C_LocalTransform{vec3(ownerX, 0.0f, 2.0f)},
                C_RotationMode{RotationMode::DETACHED_REVOXELIZE},
                canvas,
                C_FogExempt{}
            );
        } else if (demo.detached_.body_) {
            demo.detached_.canvasOwner_ = IREntity::createEntity(
                C_LocalTransform{vec3(ownerX, 0.0f, 2.0f)},
                C_RotationMode{RotationMode::DETACHED_REVOXELIZE},
                canvas
            );
        } else {
            demo.detached_.canvasOwner_ = IREntity::createEntity(
                C_LocalTransform{vec3(ownerX, 0.0f, 2.0f)},
                C_RotationMode{RotationMode::DETACHED_REVOXELIZE},
                canvas,
                C_FogField{}
            );
        }
        return;
    }

    // --edge-zcost-asym: the vision disc as an XY radius with ASYMMETRIC
    // up/down height costs (freeBand 0). Set once at the origin with the observer
    // at floor level — nothing re-clears it, so it persists across
    // warmup/settle/capture — and leave the grid all-unexplored so ONLY the disc
    // reveals.
    if (demo.edge_.zCostAsym_) {
        IRPrefab::Fog::setVisionCircle(
            0.0f,
            0.0f,
            kEdgeZCostRadius,
            kFogVisionEdgeDefault,
            kEdgeZCostObserverZ,
            kEdgeZCostAsymUpCost,
            kEdgeZCostAsymDownCost,
            kEdgeZCostAsymFreeBand
        );

        // LOCAL floor patch under the UP side only (X < 0), NOT the shared
        // full-disc createEdgeGroundSlab(): the DOWN counterpart's near-observer
        // cap sits at observer height, the SAME z-range the floor's own thin
        // slab occupies, so a floor sharing its XY footprint would win the
        // depth test and occlude it outright (empirically confirmed — the same
        // reason the up pillar's own base merges invisibly into the floor
        // rather than poking through it). Leaving the down side floor-less
        // makes the down block's own near face the exposed "ground" there.
        IREntity::createEntity(
            C_LocalTransform{vec3(-10.0f, 0.0f, 5.0f)},
            C_VoxelSetNew{IRMath::ivec3{20, 60, 3}, Color{90, 100, 120, 255}, true},
            C_FogField{}
        );

        // UP pillar (identical shape to --edge-zcost's): base near the floor
        // reveals, top at z ≈ -24 (|dzUp| ≈ 28.5) fades fast under
        // kEdgeZCostAsymUpCost.
        IREntity::createEntity(
            C_LocalTransform{vec3(-kEdgeZCostAsymUpXOffset, 0.0f, -10.0f)},
            C_VoxelSetNew{IRMath::ivec3{4, 4, 28}, Color{120, 200, 240, 255}, true},
            C_FogField{}
        );

        // DOWN counterpart, floor-less footprint, short because the render
        // cull's reach is not symmetric in Z: spans observer height (z≈5,
        // |dzDown|≈0.5, fully revealed) to z≈9 (|dzDown|≈4.5). Under the much smaller
        // kEdgeZCostAsymDownCost it stays fully revealed across that reach —
        // contrast confirmed against a mirrored (zCostUp-equal) cost, which
        // pushes the far end past the disc radius.
        IREntity::createEntity(
            C_LocalTransform{vec3(kEdgeZCostAsymDownXOffset, 0.0f, 7.0f)},
            C_VoxelSetNew{IRMath::ivec3{4, 4, 4}, Color{130, 230, 150, 255}, true},
            C_FogField{}
        );
        return;
    }

    // --edge-zcost-ceiling: the same disc + pillar geometry as
    // --edge-zcost, but with a penalty-free height BAND and a near-radius
    // zCostUp so the reveal collapses within ~1 unit past the band instead of
    // fading linearly — a hard ceiling. zCostDown is left at the mirror
    // sentinel (unused: the pillar/cube pair only exercises the up side).
    if (demo.edge_.zCostCeiling_) {
        IRPrefab::Fog::setVisionCircle(
            0.0f,
            0.0f,
            kEdgeZCostRadius,
            kFogVisionEdgeDefault,
            kEdgeZCostObserverZ,
            kEdgeZCostCeilingUpCost,
            IRComponents::kFogVisionZCostMirrorUp,
            kEdgeZCostCeilingFreeBand
        );

        // Low floor slab — its z sits at observer height, well inside the
        // penalty-free band, so the whole disc-interior floor reveals.
        createEdgeGroundSlab();

        // Central TALL pillar at the observer's XY, same shape as --edge-zcost's:
        // the section within kEdgeZCostCeilingFreeBand units above the observer
        // (z from ~4.5 down to ~-3.5) reads fully revealed — the band — then cuts
        // off within ~1 unit past it as kEdgeZCostCeilingUpCost drives the
        // effective distance past the disc radius almost immediately.
        demo.ceiling_.pillar_ = IREntity::createEntity(
            C_LocalTransform{vec3(0.0f, 0.0f, -10.0f)},
            C_VoxelSetNew{IRMath::ivec3{4, 4, 28}, Color{120, 200, 240, 255}, true},
            C_FogField{}
        );

        // A LOW wide cube a few cells off-origin, well inside both the disc and
        // the free band, so it stays fully revealed as a baseline contrast
        // against the pillar's sharp cutoff.
        IREntity::createEntity(
            C_LocalTransform{vec3(6.0f, 0.0f, 2.0f)},
            C_VoxelSetNew{IRMath::ivec3{5, 5, 4}, Color{130, 230, 150, 255}, true},
            C_FogField{}
        );
        if (demo.misc_.perAxisOverflow_) {
            IREntity::createEntity(
                C_LocalTransform{vec3(18.0f, 0.0f, 2.0f)},
                C_VoxelSetNew{IRMath::ivec3{4, 4, 4}, Color{220, 180, 70, 255}, true},
                C_FogField{}
            );
        }
        return;
    }

    // --edge-zcost: the vision disc as an XY radius with a Z-cost height
    // penalty. Set the disc once at the origin with the observer at floor level
    // and a positive zCost — nothing re-clears it, so it persists across
    // warmup/settle/capture — and leave the grid all-unexplored so ONLY the disc
    // (with its height penalty) reveals.
    if (demo.edge_.zCost_) {
        IRPrefab::Fog::setVisionCircle(
            0.0f,
            0.0f,
            kEdgeZCostRadius,
            kFogVisionEdgeDefault,
            kEdgeZCostObserverZ,
            kEdgeZCostFactor
        );

        // Low floor slab — its z sits at observer height (~kEdgeZCostObserverZ),
        // so |z - observerZ| is small and the whole disc-interior floor reveals.
        createEdgeGroundSlab();

        // Central TALL pillar at the observer's XY (distXY 0): iso +Z is downward,
        // so center it well ABOVE the floor to stand a tall column up. Its BASE
        // (z near the floor, ~4) reveals — |z - observerZ| small — while its TOP
        // (z ≈ -24, far above the observer) is penalized past the disc radius:
        // effective distance dist_xy + zCost*|z - observerZ| = 0 + 1*|−24−4.5| ≈
        // 28.5 ≫ radius 14, so it fades then drops (own-column clip), showing the
        // revealed floor behind. The height fade down its length is the headline.
        IREntity::createEntity(
            C_LocalTransform{vec3(0.0f, 0.0f, -10.0f)},
            C_VoxelSetNew{IRMath::ivec3{4, 4, 28}, Color{120, 200, 240, 255}, true},
            C_FogField{}
        );

        // A LOW wide cube a few cells off-origin, still well inside the disc: its
        // z stays near the floor, so it reveals fully at the same XY band where the
        // tall pillar's top fades — the side-by-side "same XY, different height"
        // contrast that reads the penalty as a height effect, not an XY one.
        IREntity::createEntity(
            C_LocalTransform{vec3(6.0f, 0.0f, 2.0f)},
            C_VoxelSetNew{IRMath::ivec3{5, 5, 4}, Color{130, 230, 150, 255}, true},
            C_FogField{}
        );
        return;
    }

    registerObserverControls(demo);

    // VISIBLE state: a reveal circle around the origin. Everything inside
    // renders at full color.
    IRPrefab::Fog::revealRadius(0, 0, kRevealRadius);

    // EXPLORED state: a "memory" band of cells in the Euclidean rings just
    // outside the visible circle. revealRadius leaves these untouched, so
    // setting them to kFogStateExplored produces the desaturate+darken band
    // the fog pass applies to remembered-but-not-visible terrain. Beyond the
    // band, cells stay kFogStateUnexplored (black) — the third state.
    const int innerSq = kRevealRadius * kRevealRadius;
    const int outerSq = (kRevealRadius + kBandWidth) * (kRevealRadius + kBandWidth);
    for (int wy = -(kRevealRadius + kBandWidth); wy <= kRevealRadius + kBandWidth; ++wy) {
        for (int wx = -(kRevealRadius + kBandWidth); wx <= kRevealRadius + kBandWidth; ++wx) {
            const int distSq = wx * wx + wy * wy;
            if (distSq > innerSq && distSq <= outerSq) {
                IRPrefab::Fog::setCell(wx, wy, IRComponents::kFogStateExplored);
            }
        }
    }
}

} // namespace FogDemo
