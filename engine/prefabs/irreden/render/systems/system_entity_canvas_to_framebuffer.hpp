#ifndef SYSTEM_ENTITY_CANVAS_TO_FRAMEBUFFER_H
#define SYSTEM_ENTITY_CANVAS_TO_FRAMEBUFFER_H

#include <irreden/ir_render.hpp>
#include <irreden/render/shader.hpp>
#include <irreden/render/shader_names.hpp>
#include <irreden/render/vao.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_entity.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_platform.hpp>

#include <irreden/render/components/component_entity_canvas.hpp>
#include <irreden/render/systems/system_fog_reveal_eval_canvas.hpp>
#include <irreden/render/components/component_canvas_fog_of_war.hpp>
#include <irreden/render/components/component_triangle_canvas_textures.hpp>
#include <irreden/render/camera.hpp>
#include <irreden/render/gpu_stage_timing.hpp>
#include <irreden/render/gpu_stage_timing_observer.hpp>
#include <irreden/render/components/component_trixel_framebuffer.hpp>
#include <irreden/render/components/component_frame_data_trixel_to_framebuffer.hpp>
#include <irreden/entity/components/component_world_transform.hpp>
#include <irreden/render/entity_canvas.hpp>
#include <irreden/render/fog_of_war.hpp>
#include <irreden/render/gather_filter_diagnostic.hpp>
#include <irreden/render/composite_draw_witness.hpp>
#include <irreden/input/components/component_hitbox_2d.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <utility>
#include <vector>

using namespace IRComponents;
using namespace IRRender;
using namespace IRMath;

namespace IRSystem {

// The composite's per-frame instance capacity is the live entity-canvas
// budget: CANVAS_RESIDENCY holds a world to it, so a creation running that
// policy never reaches the drop below.
constexpr int kMaxEntityCanvasInstances = IRConstants::kEntityCanvasLiveBudget;

template <> struct System<ENTITY_CANVAS_TO_FRAMEBUFFER> {
    using GhostEval = System<FOG_REVEAL_EVAL_CANVAS_GHOST>;
    using DrawKind = IRPrefab::CompositeDrawWitness::DrawKind;
    struct CanvasInstance {
        FrameDataTrixelToFramebuffer frameData_;
        const C_TriangleCanvasTextures *textures_;
        IREntity::EntityId entity_;
        vec2 framebufferCenter_;
        vec2 framebufferExtent_;
    };

    // Per-frame instance list, gathered in tick and consumed in endTick.
    // System-owned state lives on System<N> (registerSystem member form), not
    // in function-local statics.
    std::vector<CanvasInstance> instances_;
    bool capacityWarningEmitted_ = false;
    // IR_GATHER_FILTER_DIAGNOSTIC, resolved once in create().
    IRRender::GatherFilterDiagnostic gatherFilterDiagnostic_ =
        IRRender::GatherFilterDiagnostic::NEAREST;
    std::vector<std::pair<IREntity::EntityId, C_HitBox2D *>> hitboxes_;
    const std::vector<GhostEval::HeldPose> *heldGhostPoses_ = nullptr;
    IRPrefab::CompositeDrawWitness::Recorder drawWitness_;

    // Frame constants snapshotted once in beginTick because they are constant
    // across every visible detached entity in a frame. fbRes_ comes from the
    // "mainFramebuffer" named entity, fetched
    // non-optionally in beginTick (the named entity is stood up at pipeline
    // init and never destroyed during the render loop — the same precondition
    // the former per-entity getComponent carried).
    vec2 fbRes_{};
    vec2 mainCanvasSize_{};
    // The EFFECTIVE camera iso offset (`getEffectiveCameraIso()`), NOT the raw
    // `getCameraPosition2DIso()`. Placement must pivot with the GRID/world content
    // it composites against: the main canvas (TRIXEL_TO_FRAMEBUFFER / voxel raster
    // / SDF) positions everything relative to the effective offset, which applies
    // the RotationPivotMode focus correction so camera Z-yaw pivots
    // about the on-screen focus. Reading the raw offset here
    // made detached entities pivot about the world origin while GRID pivoted about
    // the focus, so they drifted apart as the camera yawed — the canvas_stress
    // detached canary's rotation jitter. The two coincide at yaw 0 (effective ==
    // raw), so cardinal frames stay byte-identical. (The de-tile GATHER parity
    // below stays keyed to the entity's FIXED world iso, `entityIso`, not this
    // camera offset, preventing a stripe when the camera moves.)
    vec2 effectiveCameraIso_{};
    vec2 cameraZoom_{};
    float visualYaw_ = 0.0f;
    bool spatialView_ = false;
    vec4 viewToWorld_{};
    IRMath::OrthographicViewBasis spatialViewBasis_{};
    vec2 cameraFramebufferOffset_{};
    // Global voxel subdivision factor the SHARED framebuffer depth buffer runs
    // at this frame (the main world canvas + SDF floor encode depth as
    // worldDepth × effSub × 4). A world-placed detached canvas rasters its pool
    // at its OWN (possibly capped) sub, so its model-frame depth must be
    // rescaled into these units before it can depth-sort against world geometry
    // — the world-placed depth contract.
    int effectiveSub_ = 1;
    std::uint32_t fogUnexploredColorPacked_ = IRMath::IRColors::kBlack.toPackedRGBA();

    static std::uint32_t packNormalizedColor(const vec4 &color) {
        const auto channel = [](float value) {
            return static_cast<std::uint8_t>(
                IRMath::roundHalfUp(IRMath::clamp(value, 0.0f, 1.0f) * 255.0f)
            );
        };
        return IRMath::Color{channel(color.r), channel(color.g), channel(color.b), channel(color.a)}
            .toPackedRGBA();
    }

    void collectHitboxes() {
        hitboxes_.clear();
        hitboxes_.reserve(kMaxEntityCanvasInstances);
        IREntity::forEachComponent<C_HitBox2D>([this](IREntity::EntityId &id, C_HitBox2D &hitbox) {
            hitbox.screenSpaceCenter_ = false;
            hitbox.screenSpacePlaced_ = false;
            hitboxes_.emplace_back(id, &hitbox);
        });
        std::sort(hitboxes_.begin(), hitboxes_.end(), [](const auto &lhs, const auto &rhs) {
            return lhs.first < rhs.first;
        });
    }

    // Snapped-zoom camera term of a detached canvas's framebuffer centre: the
    // whole framebuffer pixels in the camera's sub-cell offset, Y-up. The main
    // canvas is the framebuffer at half its width in trixels, so at any even
    // framebuffer width the extents' ratio times the zoom is the exact pitch.
    static vec2 snappedCameraFramebufferOffset(
        vec2 effectiveCameraIso, vec2 framebufferResolution, vec2 cameraZoom, vec2 mainCanvasSize
    ) {
        return IRMath::cameraSnappedDetachedOffset(
            effectiveCameraIso,
            framebufferResolution * cameraZoom / mainCanvasSize
        );
    }

    static void publishHitboxPlacement(
        C_HitBox2D &hitbox,
        float framebufferHeight,
        const vec2 &entityFbCenter,
        const vec2 &framebufferExtent,
        int pickPriority,
        int isoDepth
    ) {
        hitbox.centerScreen_ = vec2(entityFbCenter.x, framebufferHeight - entityFbCenter.y);
        hitbox.halfExtent_ = framebufferExtent * 0.5f;
        hitbox.pickPriority_ = pickPriority;
        hitbox.isoDepth_ = isoDepth;
        hitbox.screenSpacePlaced_ = true;
    }

    void beginTick() {
        heldGhostPoses_ = &IRPrefab::Fog::heldCanvasGhostPoses();
        instances_.clear();
        instances_.reserve(kMaxEntityCanvasInstances);
        collectHitboxes();

        const int liveCanvasCount = IRPrefab::EntityCanvas::count();
        if (IRPrefab::EntityCanvas::consumeCapacityWarning(
                liveCanvasCount,
                kMaxEntityCanvasInstances,
                capacityWarningEmitted_
            )) {
            IRE_LOG_WARN(
                "Entity canvas count {} exceeds composite capacity {}; surplus canvases are hidden",
                liveCanvasCount,
                kMaxEntityCanvasInstances
            );
        }

        // Hoist the frame constants out of the per-entity tick. The
        // "mainFramebuffer" named entity is stood up at pipeline init and never
        // destroyed during the render loop, so the non-optional getComponent
        // carries the same precondition the per-entity read did.
        auto &framebuffer = IREntity::getComponent<C_TrixelCanvasFramebuffer>("mainFramebuffer");
        fbRes_ = vec2(framebuffer.getResolutionPlusBuffer());
        mainCanvasSize_ = IRRender::getMainCanvasSizeTrixels();
        effectiveCameraIso_ = IRRender::getEffectiveCameraIso();
        cameraZoom_ = IRRender::getCameraZoom();
        visualYaw_ = IRPrefab::Camera::getYaw();
        spatialView_ = IRRender::isSpatialViewEnabled();
        viewToWorld_ = IRPrefab::Camera::getRotationQuat();
        spatialViewBasis_ = IRMath::orthographicViewBasis(viewToWorld_);

        // Private canvas transforms use Y-up coordinates on both backends.
        // Consume whole framebuffer pixels; the final upscale owns the residual.
        // Under the continuous zoom policy the term comes from the frame's
        // published sample, so a detached canvas lands on the same whole
        // offset and phase as the world content around it.
        const IRMath::CameraRasterPhase *zoomFrame =
            IRPrefab::Camera::zoomFrame(effectiveCameraIso_, cameraZoom_);
        cameraFramebufferOffset_ = zoomFrame != nullptr
                                       ? vec2(IRMath::cameraRasterDetachedOffset(*zoomFrame))
                                       : snappedCameraFramebufferOffset(
                                             effectiveCameraIso_,
                                             fbRes_,
                                             cameraZoom_,
                                             mainCanvasSize_
                                         );

        effectiveSub_ = IRRender::getVoxelRenderEffectiveSubdivisions();
        fogUnexploredColorPacked_ = IRMath::IRColors::kBlack.toPackedRGBA();
        const IREntity::EntityId activeCanvas = IRRender::getActiveCanvasEntityOrNull();
        if (activeCanvas != IREntity::kNullEntity) {
            if (auto fog = IREntity::getComponentOptional<C_CanvasFogOfWar>(activeCanvas)) {
                fogUnexploredColorPacked_ =
                    packNormalizedColor((*fog)->observers_.unexploredColor_);
            }
        }
    }

    void tick(
        IREntity::EntityId entity,
        const C_EntityCanvas &entityCanvas,
        const C_WorldTransform &worldTransform
    ) {
        const C_WorldTransform *pose = &worldTransform;
        if (entityCanvas.fogGhost_) {
            const auto &held = *heldGhostPoses_;
            const auto it = std::lower_bound(
                held.begin(),
                held.end(),
                entity,
                [](const auto &entry, IREntity::EntityId id) { return entry.entity_ < id; }
            );
            if (it != held.end() && it->entity_ == entity) {
                pose = &it->pose_;
            }
        }
        C_HitBox2D *hitbox = nullptr;
        const auto hitboxIt = std::lower_bound(
            hitboxes_.begin(),
            hitboxes_.end(),
            entity,
            [](const auto &entry, IREntity::EntityId id) { return entry.first < id; }
        );
        if (hitboxIt != hitboxes_.end() && hitboxIt->first == entity) {
            hitbox = hitboxIt->second;
            hitbox->screenSpaceCenter_ = true;
        }
        if (!entityCanvas.visible_ || entityCanvas.fogHidden_ ||
            entityCanvas.canvasEntity_ == IREntity::kNullEntity ||
            static_cast<int>(instances_.size()) >= kMaxEntityCanvasInstances) {
            return;
        }

        auto texOpt =
            IREntity::getComponentOptional<C_TriangleCanvasTextures>(entityCanvas.canvasEntity_);
        if (!texOpt.has_value())
            return;
        auto *canvasTextures = texOpt.value();

        // Density compensation. The detached canvas rastered its
        // pool at `renderedSubdivisions_` (cubeSub) — possibly ABOVE the global
        // effSub when the footprint cap left room on a generously sized
        // canvas. The composite must mirror what the main world canvas does with
        // effSub (`canvasZoomLevel_ = cameraZoom / effSub`,
        // system_trixel_to_framebuffer.hpp): divide cubeSub out of the quad
        // scale + the de-tile gather density so apparent on-screen size and gather
        // sampling are functions of camera zoom × world extent ONLY, never of the
        // internal raster resolution. Without it the on-screen extent is
        // `footprint × cubeSub × fbRes × zoom / mainCanvasSize` — the cubeSub factor
        // oversizes the solid (the main canvas divides it back out; this path never
        // got the mirror) — and the gather minifies the cubeSub-density tiles
        // against a NEAREST 1:1-assuming parity reconstruction (see-through gaps).
        // cubeSub == 0 (no voxel raster this frame: a pure SDF/text overlay canvas)
        // or 1 ⇒ densityZoom == cameraZoom and every divide/scale below is identity,
        // so the existing tight-canvas / cardinal / overlay cases stay byte-identical.
        const float cubeSubDensity =
            static_cast<float>(IRMath::max(canvasTextures->renderedSubdivisions_, 1));
        const vec2 densityZoom = cameraZoom_ / vec2(cubeSubDensity);

        // The detached canvas texture is rasterized camera-yaw-zeroed in
        // the entity's own model space (buildVoxelFrameData's detached
        // branch), so its de-tile gather phase is keyed to the entity's
        // FIXED world iso position — constant under camera yaw, reused
        // below as `-entityIso` for the gather's `cameraTrixelOffset_`
        // parity, preventing a stripe. The
        // screen PLACEMENT, by contrast, must orbit with the rotating
        // world: project the world position under the camera's continuous
        // Z-yaw and add the EFFECTIVE camera offset (the pivot
        // correction), exactly as the world / SDF content does
        // (system_shapes_to_trixel via pos3DtoPos2DIsoYawed + the effective
        // offset). The two coincide at yaw == 0, so cardinal frames stay
        // byte-identical.
        vec2 entityIso = pos3DtoPos2DIso(pose->translation_);
        vec2 entityIsoPlacement =
            (spatialView_ && !entityCanvas.screenLocked_
                 ? IRMath::projectOrthographic(pose->translation_, spatialViewBasis_)
                 : pos3DtoPos2DIsoYawed(pose->translation_, visualYaw_)) +
            pos3DtoPos2DIso(canvasTextures->renderedCellOffset_);

        ivec2 mainCanvasSizeI = ivec2(mainCanvasSize_);
        vec2 canvasOriginZ1 = vec2(trixelOriginOffsetZ1(mainCanvasSizeI));
        vec2 entityOnMainCanvas =
            canvasOriginZ1 + IRMath::floor(effectiveCameraIso_) + entityIsoPlacement;
        vec2 normalizedPos = entityOnMainCanvas / mainCanvasSize_;

        vec2 entityAPos = vec2(normalizedPos.x - 0.5f, 0.5f - normalizedPos.y);
        // Canvas density affects texture scale, never camera placement.
        const vec2 texelFb = fbRes_ * cameraZoom_ / mainCanvasSize_ / vec2(cubeSubDensity);
        vec2 entityFbCenter = vec2(
            fbRes_.x * 0.5f + cameraFramebufferOffset_.x + entityAPos.x * fbRes_.x * cameraZoom_.x,
            fbRes_.y * 0.5f + cameraFramebufferOffset_.y + entityAPos.y * fbRes_.y * cameraZoom_.y
        );
        // Texture Y increases down while framebuffer Y increases up. Cancel
        // the (-1,-1) canvas-origin offset in that framebuffer basis.
        entityFbCenter += vec2(texelFb.x, -texelFb.y);

        vec2 entityScale = vec2(entityCanvas.canvasSize_) / mainCanvasSize_;
        // Placement only: the composite places each detached canvas
        // texture at the entity's iso position, axis-aligned. A
        // DETACHED entity's full SO(3) rotation is baked into the
        // canvas texture itself by the voxel emit (via
        // PROPAGATE_CANVAS_ROTATION → C_CanvasLocalRotation →
        // VOXEL_TO_TRIXEL_STAGE_1), so the composite TRS no longer
        // applies any rotation.
        //
        // WORLD-PLACED (default) vs SCREEN-LOCKED OVERLAY (opt-out).
        // By DEFAULT every detached canvas — DETACHED and DETACHED_REVOXELIZE
        // alike — depth-participates: `distanceOffset_` (below) is the entity's
        // world iso depth (x+y+z), so the canvas's pool-centered trixel
        // distances land in the shared world depth band and depth-sort against
        // GRID solids, the floor, and each other on the GRID convention.
        // Source faces and revoxelized canvases also cast and receive world
        // lighting through their respective geometry origins.
        // `C_EntityCanvas::screenLocked_` is the explicit opt-OUT for genuine
        // overlay cases (HUD props, billboards, floating showcases): the model
        // Z is a constant 0 and `distanceOffset_` stays 0, so the canvas
        // composites at the SAME fixed framebuffer depth regardless of the
        // entity's world iso depth — a cheap 2D overlay at the iso screen
        // position. See docs/design/detached-canvas-depth-default.md for the
        // world-placed versus screen-locked contract.
        // The quad SCALE divides cubeSub out via `densityZoom` (= cameraZoom /
        // cubeSub) so the on-screen extent is `footprint × fbRes × zoom /
        // mainCanvasSize` — independent of the internal raster resolution and equal
        // to the GRID twin's apparent size. Only the scale carries
        // the divide; `entityFbCenter` (the placement / translate) keeps full
        // cameraZoom so the canvas CENTER still tracks the entity's world iso
        // position. The cube sits at the canvas center (the pool is centered), so
        // shrinking the quad about entityFbCenter reduces the apparent size without
        // moving the solid. At cubeSub == 1 densityZoom == cameraZoom (byte-identical).
        const vec2 framebufferExtent{
            fbRes_.x * densityZoom.x * entityScale.x,
            fbRes_.y * densityZoom.y * entityScale.y
        };
        const bool foregroundPriority =
            !entityCanvas.screenLocked_ && entityCanvas.depthPriority_ != 0;

        if (hitbox != nullptr) {
            publishHitboxPlacement(
                *hitbox,
                fbRes_.y,
                entityFbCenter,
                framebufferExtent,
                foregroundPriority ? 1 : 0,
                spatialView_ && !entityCanvas.screenLocked_
                    ? static_cast<int>(IRMath::floor(
                          IRMath::orthographicDepth(pose->translation_, spatialViewBasis_) *
                          effectiveSub_
                      ))
                    : IRRender::pickIsoDepthForWorldPosition(
                          pose->translation_,
                          visualYaw_,
                          effectiveSub_,
                          canvasTextures->renderedSampleLayout_
                      )
            );
        }

        FrameDataTrixelToFramebuffer fd{};
        fd.trixelSampleLayout_ = static_cast<int>(canvasTextures->renderedSampleLayout_);
        fd.gatherFilterDiagnostic_ = IRPrefab::GatherFilter::diagnosticForDraw(
            gatherFilterDiagnostic_,
            !entityCanvas.screenLocked_,
            canvasTextures->renderedSampleLayout_
        );
        const std::uint8_t fogBodyFactor =
            IRPrefab::Fog::quantizeRevealFactor(entityCanvas.fogRevealFactor_);
        fd.fogBodyFactorEncoded_ =
            fogBodyFactor == 255u ? 0u : static_cast<std::uint32_t>(fogBodyFactor) + 1u;
        fd.fogUnexploredColorPacked_ = fogUnexploredColorPacked_;
        placeGatherQuad(fd, fbRes_, entityFbCenter, framebufferExtent, vec2(canvasTextures->size_));
        fd.canvasZoomLevel_ = densityZoom;
        // The gather's canvas offset scales with the raster density, the
        // direct mirror of the main canvas's `cameraTrixelOffset_ *= effSub`
        // (system_trixel_to_framebuffer.hpp). `-entityIso` is in base world
        // units; the canvas rasters cubeSub texels per base unit, so the
        // gather's hovered-texel position term (`… + canvasOffset`) must see
        // the offset in canvas-texel units. At cubeSub == 1 this is unchanged
        // (byte-identical).
        fd.cameraTrixelOffset_ = -entityIso * vec2(cubeSubDensity);
        fd.textureOffset_ = vec2(0.0f);
        // Model depth and the owner origin must share framebuffer depth units.
        // Source faces retain fractional placement; sampled canvases retain
        // cell-aligned depth. Screen-locked overlays keep offset zero.
        const int cubeSub = canvasTextures->renderedSubdivisions_;
        // Foreground depth uses a two-tier partition. A world-placed canvas with
        // depthPriority_ set renders
        // unconditionally in front of the floor / any world geometry below it,
        // independent of world extent. screenLocked_ overlays already sit at a
        // fixed near depth, so priority is meaningless there (and stays the
        // byte-identical overlay path).
        float depthScale = 1.0f;
        int compositeDistanceOffset = 0;
        if (!entityCanvas.screenLocked_) {
            // Model-frame rawDist → shared framebuffer depth units. Foreground and
            // world-placed alike rescale by effSub / cubeSub so the canvas's own
            // (possibly capped) raster self-occludes at the right
            // resolution; they differ only in the OFFSET folded in below.
            if (cubeSub >= 1) {
                depthScale = static_cast<float>(effectiveSub_) / static_cast<float>(cubeSub);
            }
            if (foregroundPriority) {
                // Per-trixel priority tiers: the gather
                // (f_trixel_to_framebuffer) now CENTERS a foreground fragment on
                // its resolved tier's center (depthForegroundTierCenter) and clamps
                // into that tier's disjoint sub-range, so the CPU offset is no
                // longer the band-center carrier — leave it 0. Shader-side centering
                // lets the per-trixel override re-center a fragment bumped above the
                // entity tier. The world iso-depth is still intentionally NOT added
                // — priority OVERRIDES world depth ordering; only the screen
                // PLACEMENT above tracks the world.
                compositeDistanceOffset = 0;
            } else {
                // Without a raster density, source geometry still retains its origin;
                // its depth quantization is one world iso unit.
                compositeDistanceOffset =
                    spatialView_
                        ? static_cast<int>(IRMath::roundHalfUp(
                              IRMath::orthographicDepth(pose->translation_, spatialViewBasis_) *
                              (cubeSub >= 1 ? effectiveSub_ * kDepthEncodeShift : 1)
                          ))
                        : IRRender::canvasWorldDepthOffset(
                              pose->translation_,
                              visualYaw_,
                              cubeSub >= 1 ? effectiveSub_ * kDepthEncodeShift : 1,
                              canvasTextures->renderedSampleLayout_
                          );
                if (cubeSub >= 1) {
                    const vec3 phase = canvasTextures->renderedCellOffset_;
                    compositeDistanceOffset += IRMath::pos3DtoDistanceYawed(
                        phase * static_cast<float>(effectiveSub_ * kDepthEncodeShift),
                        0.0f
                    );
                }
            }
        }
        fd.distanceOffset_ = compositeDistanceOffset;
        // Per-fragment depth tier. The gather resolves
        // tier = max(perEntityTier /*this*/, perTrixelTier /*id carrier*/). A
        // non-zero depthPriority_ selects the single ENTITY-foreground tier (1);
        // the per-trixel-override tier (2) is authored per voxel, never here. tier 0
        // (world) is clamped out of the reserved band.
        fd.depthPriorityMode_ = foregroundPriority ? 1 : 0;
        // No-priority perf fast-path: forward the child canvas's stamp so
        // a rotating/static detached solid that carries per-trixel priority (via
        // the re-voxelize source set) still decodes its tier, while a
        // no-priority detached solid takes the fast path. This composite never
        // hover-picks (mouseHoveredTriangleIndex below is off-screen), so the flag
        // is the sole gate here.
        fd.anyPerTrixelPriority_ = canvasTextures->anyPerTrixelPriority_;
        fd.mouseHoveredTriangleIndex_ = vec2(-1000000.0f);
        fd.presentedPickEnabled_ = 0;
        fd.effectiveSubdivisionsForHover_ = vec2(cubeSubDensity, depthScale);
        fd.detachedResidual_ = canvasTextures->sourceFaceRotation_;
        fd.detachedDepthAxis_ = viewToWorld_;
        fd.showHoverHighlight_ = 0.0f;

        CanvasInstance inst{};
        inst.frameData_ = fd;
        inst.textures_ = canvasTextures;
        inst.entity_ = entity;
        inst.framebufferCenter_ = entityFbCenter;
        inst.framebufferExtent_ = framebufferExtent;
        instances_.push_back(inst);
    }

    void endTick() {
        if (instances_.empty())
            return;

        auto &framebuffer = IREntity::getComponent<C_TrixelCanvasFramebuffer>("mainFramebuffer");
        framebuffer.bindFramebuffer();

        auto *frameDataBuffer = IRRender::getNamedResource<Buffer>("TrixelToFramebufferFrameData");
        IRRender::getNamedResource<VAO>("QuadVAO")->bind();
        IRRender::device()->setPolygonMode(PolygonMode::FILL);

        // Texture content and source faces share the framebuffer depth domain.
        // Source-face canvases retain the texture layer for SDFs and overlays.
        auto *canvasProgram =
            IRRender::getNamedResource<ShaderProgram>("CanvasToFramebufferProgram");
        auto *sourceProgram = IRRender::getNamedResource<ShaderProgram>("SourceFaceScatterProgram");
        auto *sourceEarlyProgram =
            IRRender::getNamedResource<ShaderProgram>("SourceFaceScatterEarlyProgram");
        auto *activeMask = IRRender::getNamedResource<Buffer>("VoxelActiveMaskBuffer");
        auto *compacted = IRRender::getNamedResource<Buffer>("CompactedVoxelIndices");
        auto *sunFrame = IRRender::getNamedResourceOrNull<Buffer>("ComputeSunShadowFrameData");
        auto *sunDepth = IRRender::getNamedResourceOrNull<Buffer>("SunShadowDepthMap");
        static_assert(
            sizeof(FrameDataTrixelToFramebuffer) >= sizeof(FrameDataSun),
            "Unlit fragment aliases must satisfy the complete sun uniform layout"
        );
        // Without lighting systems every emitted face retains baked color. Metal
        // still requires valid declared bindings; the frame buffer is never read
        // through these inert aliases on that path.
        (sunFrame ? sunFrame : frameDataBuffer)
            ->bindBase(BufferTarget::UNIFORM, kBufferIndex_FrameDataSun);
        (sunDepth ? sunDepth : frameDataBuffer)
            ->bindBase(BufferTarget::SHADER_STORAGE, kBufferIndex_SunShadowDepthMap);
        // The composite depth-tests
        // each detached canvas against the world depth the gather wrote (so world
        // geometry occludes a detached solid) and WRITES its winning fragment's
        // gl_FragDepth (f_trixel_to_framebuffer.glsl) so a detached solid occludes
        // the floor and other detached instances. Enable depth writes explicitly
        // here and restore them afterward, so upstream state cannot silently
        // disable composite depth writes. The canvas_stress --depth-probe-assert
        // canary is
        // documented in depth_probe.hpp. All instances, including screen-locked
        // overlays, write depth.
        IRRender::device()->setDepthTest(true);
        IRRender::device()->setDepthWrite(true);
        const bool witnessed = drawWitness_.beginFrame();
        const auto draws = [&](auto &&bracket) {
            canvasProgram->use();
            for (std::size_t i = 0; i < instances_.size(); ++i) {
                const CanvasInstance &inst = instances_[i];
                frameDataBuffer->subData(0, sizeof(FrameDataTrixelToFramebuffer), &inst.frameData_);
                inst.textures_->bind(0, 1, 2);
                if (inst.textures_->renderedSampleLayout_ == TrixelSampleLayout::SOURCE_FACES) {
                    inst.textures_->sourceFaces_.second->bindBase(
                        BufferTarget::SHADER_STORAGE,
                        kBufferIndex_SourceVoxelFaces
                    );
                    inst.textures_->sourceFaceOrder_.second->bindBase(
                        BufferTarget::SHADER_STORAGE,
                        kBufferIndex_PerAxisCellCompacted
                    );
                    // The GPU producer bounds the entire canvas. Exactly one
                    // shader accepts it, preserving face order even at clamp
                    // boundaries.
                    for (auto *program : std::array{sourceEarlyProgram, sourceProgram}) {
                        program->use();
                        bracket(
                            i,
                            program == sourceEarlyProgram ? DrawKind::SOURCE_EARLY
                                                          : DrawKind::SOURCE_FALLBACK,
                            [&] {
                                IRRender::device()->drawElementsInstancedIndirect(
                                    DrawMode::TRIANGLES,
                                    IndexType::UNSIGNED_SHORT,
                                    inst.textures_->sourceFaces_.second,
                                    0
                                );
                            }
                        );
                    }
                    activeMask->bindBase(
                        BufferTarget::SHADER_STORAGE,
                        kBufferIndex_VoxelActiveMask
                    );
                    compacted->bindBase(
                        BufferTarget::SHADER_STORAGE,
                        kBufferIndex_CompactedVoxelIndices
                    );
                    canvasProgram->use();
                }
                bracket(i, DrawKind::TEXTURE_LAYER, [] {
                    IRRender::device()->drawElements(
                        DrawMode::TRIANGLES,
                        IRShapes2D::kQuadIndicesLength,
                        IndexType::UNSIGNED_SHORT
                    );
                });
            }
        };
        if (!witnessed) {
            draws([](std::size_t, DrawKind, auto &&draw) { draw(); });
        } else {
            draws([this](std::size_t i, DrawKind kind, auto &&draw) {
                drawWitness_.beginShadedDraw(witnessSite(i, kind));
                draw();
                drawWitness_.endShadedDraw();
            });
            drawWitness_.beginReplay();
            draws([this](std::size_t, DrawKind, auto &&draw) {
                drawWitness_.beginOwnedDraw();
                draw();
                drawWitness_.endOwnedDraw();
            });
            drawWitness_.endFrame();
        }
        // Restore the pipeline's default depth-write so later passes are
        // unaffected — matches the setDepthWrite(true) / setDepthTest(true)
        // restore the sprite + debug-overlay passes use.
        IRRender::device()->setDepthTest(true);
        IRRender::device()->setDepthWrite(true);

        IRRender::device()->memoryBarrier(BarrierType::SHADER_STORAGE);
    }

    IRPrefab::CompositeDrawWitness::DrawSite witnessSite(std::size_t index, DrawKind kind) const {
        const CanvasInstance &inst = instances_[index];
        return {
            static_cast<int>(index),
            static_cast<std::uint64_t>(inst.entity_),
            kind,
            inst.framebufferCenter_,
            inst.framebufferExtent_,
            inst.frameData_.distanceOffset_
        };
    }

    static SystemId create() {
        IRRender::createNamedResource<ShaderProgram>(
            "SourceFaceScatterProgram",
            std::vector<ShaderStage>{
                ShaderStage{IRRender::kFileVertSourceFaceScatter, ShaderType::VERTEX},
                ShaderStage{IRRender::kFileFragSourceFaceScatter, ShaderType::FRAGMENT}
            }
        );

        IRRender::createNamedResource<ShaderProgram>(
            "SourceFaceScatterEarlyProgram",
            std::vector<ShaderStage>{
                ShaderStage{IRRender::kFileVertSourceFaceScatterEarly, ShaderType::VERTEX},
                ShaderStage{IRRender::kFileFragSourceFaceScatterEarly, ShaderType::FRAGMENT}
            }
        );

        SystemId s = registerSystem<
            ENTITY_CANVAS_TO_FRAMEBUFFER,
            C_EntityCanvas,
            const C_WorldTransform,
            AlsoWrites<C_HitBox2D>>("EntityCanvasToFramebuffer");
        IRRender::tagGpuStage(s, "entityCanvasToFb");
        auto *system = getSystemParams<System<ENTITY_CANVAS_TO_FRAMEBUFFER>>(s);
        system->gatherFilterDiagnostic_ = IRPrefab::GatherFilter::diagnosticFromEnvironment();
        system->drawWitness_.configureFromEnvironment();
        return s;
    }
};

} // namespace IRSystem

#endif /* SYSTEM_ENTITY_CANVAS_TO_FRAMEBUFFER_H */
