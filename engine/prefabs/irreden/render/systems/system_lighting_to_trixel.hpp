#ifndef SYSTEM_LIGHTING_TO_TRIXEL_H
#define SYSTEM_LIGHTING_TO_TRIXEL_H

#include <irreden/ir_render.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_platform.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>

#include <irreden/render/components/component_canvas_ao_texture.hpp>
#include <irreden/render/components/component_canvas_fog_of_war.hpp>
#include <irreden/render/components/component_canvas_light_volume.hpp>
#include <irreden/render/components/component_canvas_sun_shadow.hpp>
#include <irreden/render/components/component_triangle_canvas_textures.hpp>
#include <irreden/render/components/component_trixel_canvas_render_behavior.hpp>
#include <irreden/render/components/component_per_axis_trixel_canvases.hpp>
#include <irreden/render/components/component_canvas_local_rotation.hpp>
#include <irreden/render/components/component_glitch_subject.hpp>
#include <irreden/voxel/components/component_voxel_pool.hpp>
#include <irreden/render/per_axis_canvas.hpp>
#include <irreden/render/per_axis_surface_lighting.hpp>
#include <irreden/render/surface_lighting_route.hpp>
#include <irreden/render/shape_receiver_bindings.hpp>
#include <irreden/render/voxel_dispatch_grid.hpp>
#include <irreden/render/voxel_frame_data.hpp>
#include <irreden/render/gpu_stage_timing.hpp>
#include <irreden/render/gpu_substage_timing.hpp>
#include <irreden/render/lit_canvas_check.hpp>
#include <irreden/render/systems/system_compute_sun_shadow.hpp>
#include <irreden/render/trixel_glitch_math.hpp>
#include <irreden/ir_profile.hpp>

using namespace IRComponents;
using namespace IRMath;
using namespace IRRender;

namespace IRSystem {

// Must match local_size in c_lighting_to_trixel.glsl / .metal.
constexpr int kLightingToTrixelGroupSize = 16;
constexpr int kGlitchSourceImageUnit = IRPlatform::kIsOpenGL ? 3 : 8;

// CPU-side mirror of the GLSL/MSL `FrameDataLightingToTrixel` UBO.
// `lutEnabled_` activates palette LUT shading, which replaces the plain
// grayscale AO multiplication with a luminance-indexed palette lookup
// whose X-axis is driven by the per-pixel AO value.
// `lightVolumeEnabled_` activates flood-fill light-volume sampling: the
// per-pixel world voxel is recovered from the distance texture and the
// bound 3D light volume is sampled and additively combined with the AO
// base.
// `debugLightLevel_` is unread and remains in the UBO for std140 layout
// stability; the shader uses AO.r as the LUT X-axis input.
// `debugOverlayMode_` mirrors `IRRender::DebugOverlayMode`. Non-zero
// values short-circuit the artistic path and write false-color into
// `trixelColors` instead — see ir_render_enums.hpp for the encoding.
// std140 note: eight scalars pack at offsets 0..28 (32 bytes), then
// skyColor_ (vec4) lands at offset 32 (already 16-byte aligned), followed by the
// camera quaternion at offset 48 and canvas normal options at offset 64.
struct FrameDataLightingToTrixel {
    int lightingEnabled_ = 0;
    int lutEnabled_ = 0;
    int lightVolumeEnabled_ = 0;
    float debugLightLevel_ = 0.0f;
    int debugOverlayMode_ = 0;
    int hdrEnabled_ = 0;
    float exposure_ = 1.0f;
    float skyIntensity_ = 0.0f;
    vec4 skyColor_ = vec4(0.5f, 0.7f, 1.0f, 0.0f);
    vec4 detachedViewToWorld_ = vec4(0.0f, 0.0f, 0.0f, 1.0f);
    ivec4 normalOptions_{0};
    // .x = shape count, .y = paired finite coverage, .z = smooth-yaw store.
    ivec4 shapeReceiverOptions_{0};
};

static_assert(
    offsetof(FrameDataLightingToTrixel, detachedViewToWorld_) == 48,
    "Quaternion must begin at byte 48"
);
static_assert(
    offsetof(FrameDataLightingToTrixel, normalOptions_) == 64,
    "Canvas normal options must begin at byte 64"
);
static_assert(
    offsetof(FrameDataLightingToTrixel, shapeReceiverOptions_) == 80,
    "Shape receiver options must begin at byte 80"
);
static_assert(sizeof(FrameDataLightingToTrixel) == 96, "Lighting frame must match the shader UBO");

// Screen-space lighting application pass. Inserts between the final
// geometry stage and the compositing stage; reads the canvas distance
// texture plus per-pixel lighting inputs (currently AO via
// C_CanvasAOTexture) and modulates canvas color in place.
//
// GUI pixels are left untouched: canvases with
// `C_TrixelCanvasRenderBehavior::useCameraPositionIso_ == false` early-
// return in the tick.
template <> struct System<LIGHTING_TO_TRIXEL> {
    ShaderProgram *program_ = nullptr;
    ShaderProgram *shapeProgram_ = nullptr;
    ShaderProgram *glitchSourceProgram_ = nullptr;
    ShaderProgram *shapeGlitchSourceProgram_ = nullptr;
    // Overflow-face relight kernel: a bounded compute
    // dispatch at the tail of per-axis lighting that relights overflow entries
    // at their world position and rewrites their stored colour in
    // place, so the framebuffer scatter draws LIT slivers while rotating.
    ShaderProgram *overflowLightingProgram_ = nullptr;
    // IR_OVERFLOW_LIGHTING_DISABLE in the environment skips the relight dispatch
    // (entries stay albedo-only) — the A/B kill switch for the lit-vs-albedo
    // screenshot pair and GPU-delta diagnostics.
    bool overflowLightingDisabled_ = false;
    bool crossAxisContactDisabled_ = false;
    // Readiness requires an executed main-canvas tick preserving voxel albedo.
    bool cardinalSurfaceLightingEligible_ = false;
    bool cardinalSurfaceLightingReady_ = false;
    bool cardinalGlitchPresentationActive_ = false;
    bool cardinalGlitchSourceReady_ = false;
    // Leaves the main-canvas texels this pass skips unwritten, so its skip set
    // must equal ours on the same frame.
    const System<COMPUTE_SUN_SHADOW> *sunShadowProducer_ = nullptr;
    std::uint64_t glitchPresentationImageCreationCount_ = 0;

    void ensureGlitchSourcePrograms() {
        if (glitchSourceProgram_ != nullptr) {
            return;
        }
        glitchSourceProgram_ = IRRender::createNamedResource<ShaderProgram>(
                                   "LightingToTrixelGlitchSourceProgram",
                                   std::vector{ShaderStage{
                                       IRRender::kFileCompLightingToTrixelGlitchSource,
                                       ShaderType::COMPUTE
                                   }}
        ).second;
        shapeGlitchSourceProgram_ = IRRender::createNamedResource<ShaderProgram>(
                                        "LightingToTrixelShapesGlitchSourceProgram",
                                        std::vector{ShaderStage{
                                            IRRender::kFileCompLightingToTrixelShapesGlitchSource,
                                            ShaderType::COMPUTE
                                        }}
        ).second;
    }

    void ensureGlitchPresentationImages(C_TriangleCanvasTextures &textures) {
        if (textures.ensureGlitchPresentationImages()) {
            ++glitchPresentationImageCreationCount_;
        }
    }
    // Opt-in presentation lighting keeps the existing per-axis colors and
    // overflow entries as albedo. Publish readiness only after the main tick
    // skips their in-place relight; an eligible frame may have no main tick.
    // The switch is `IRPrefab::PerAxisSurfaceLighting`'s singleton.
    bool perAxisSurfaceLightingEligible_ = false;
    bool perAxisSurfaceLightingReady_ = false;
    // COMPOSE: FOG_TO_TRIXEL leaves the surface routes' samples to the
    // composite, which fogs them against `fogSurfaceObserversBuf_` — this
    // frame's snapshot of `mainCanvasFog_`'s observers, which the fog pass's
    // shared per-canvas upload would otherwise overwrite before the composite.
    IRPrefab::PerAxisSurfaceLighting::SurfaceFogRoute surfaceFogRoute_ =
        IRPrefab::PerAxisSurfaceLighting::SurfaceFogRoute::NONE;
    const C_CanvasFogOfWar *mainCanvasFog_ = nullptr;
    Buffer *fogSurfaceObserversBuf_ = nullptr;
    Buffer *frameDataBuf_ = nullptr;
    // Reuse the voxel pipeline's per-frame UBO so we can recover the
    // world voxel position of each pixel via the same iso math the AO
    // pass uses. Created by VOXEL_TO_TRIXEL_STAGE_1; this system runs
    // later in the pipeline so the buffer is always populated.
    Buffer *voxelFrameDataBuf_ = nullptr;
    Buffer *sunFrameDataBuf_ = nullptr;
    // Camera-anchored light-volume params UBO. Owned
    // + uploaded by COMPUTE_LIGHT_VOLUME; the lighting pass needs to
    // know the volume's world origin to map a pixel's world voxel
    // back into the volume texel.
    Buffer *lightVolumeParamsBuf_ = nullptr;
    // Light list SSBO: bound transiently at slot 4 during this pass so
    // the spot-cone factor can look up the winning light's axis / aperture /
    // apex. Owned + uploaded by COMPUTE_LIGHT_VOLUME (which binds it at slot 4
    // for its own seed pass); nothing downstream in the frame reads slot 4, so
    // no restore is needed. Only read on the has-SPOT path.
    Buffer *lightSourceBuf_ = nullptr;
    // Baked sun-aligned depth map (slot 28), created by BAKE_SUN_SHADOW_MAP.
    // The opt-in detached world-receive path re-runs the cascade
    // lookup against it at a world-placed voxel's pos. Resolved lazily (it exists
    // by the time the pipeline runs); the shader declares the SSBO unconditionally
    // (Metal kernel arg), so it must be bound every tick — the default path just
    // never reads it. Whenever LIGHTING_TO_TRIXEL runs the main canvas carries
    // C_CanvasSunShadow (asserted below), so BAKE ran and the map exists.
    Buffer *sunShadowDepthMap_ = nullptr;
    Buffer *shapeReceiverFallbackBuf_ = nullptr;
    Buffer *animationParamsBuf_ = nullptr;
    Buffer *shapeProducerFrameBuf_ = nullptr;
    // Lazily-resolved named VoxelActiveMaskBuffer — re-bound to slot 8 after
    // the overflow-lighting dispatch borrows that slot (see the restore note
    // in the per-axis block).
    Buffer *voxelActiveMaskBuf_ = nullptr;
    Texture2D *paletteLUT_ = nullptr;
    FrameDataLightingToTrixel frameData_{};
    // World camera view-to-world rotation, snapshotted in beginTick; a canvas
    // with its own camera overrides it for its dispatch.
    vec4 worldViewToWorld_{0.0f, 0.0f, 0.0f, 1.0f};

    // Smooth camera Z-yaw: main canvas + per-axis voxel canvases,
    // re-resolved every frame in beginTick. Null unless allocated (rotating).
    IREntity::EntityId perAxisCanvasEntity_ = IREntity::kNullEntity;
    C_PerAxisTrixelCanvases *perAxisCanvases_ = nullptr;

    // Lazily-resolved voxel-compaction buffers, restored onto
    // slots 25/26 after dispatchPerAxisLighting borrows them for its own
    // per-axis cell list. See IRPrefab::PerAxisCanvas::restoreVoxelCompactionSlots.
    Buffer *voxelCompactedBuf_ = nullptr;
    Buffer *voxelIndirectBuf_ = nullptr;

    // Per-pass voxel-frame author/restore + main-canvas placeholders for the
    // relaxed multi-lit-canvas archetype. Resolved
    // once per frame in beginTick; never held across frames.
    FrameDataVoxelToCanvas scratchVoxelFrame_{};
    const C_TriangleCanvasTextures *mainCanvasTextures_ = nullptr;
    const C_VoxelPool *mainVoxelPool_ = nullptr;
    const C_CanvasLocalRotation *mainCanvasRotation_ = nullptr;
    // The detached re-voxelize canvas carries no C_CanvasSunShadow /
    // C_CanvasLightVolume (its lighting is AO + directional sun + sky only).
    // The shader's isDetachedCanvas branch never samples slots 4/5 for it, but
    // Metal still requires both setTexture slots populated — so bind the main
    // canvas's as inert placeholders. Resolved in beginTick.
    const C_CanvasSunShadow *mainCanvasSunShadow_ = nullptr;
    const C_CanvasLightVolume *mainCanvasLightVolume_ = nullptr;
    const C_CanvasAOTexture *mainCanvasAO_ = nullptr;
    IRPrefab::LitCanvas::UnmatchedPassCheck litCanvasCheck_;

    void tick(
        IREntity::EntityId entity,
        const C_TriangleCanvasTextures &canvasTextures,
        const C_TrixelCanvasRenderBehavior &behavior,
        const C_CanvasAOTexture &ao
    ) {
        litCanvasCheck_.noteCanvas();
        if (!behavior.useCameraPositionIso_) {
            return;
        }
        // CPU histogram bracket — this system is not observer-tagged.
        IR_PROFILE_SCOPE("lightingToTrixel");

        // Only the main canvas moves its voxel geometry to per-axis storage during yaw.
        // Its remaining raster slots describe view-aligned SDF/text faces.
        const auto &shapeGeometry = canvasTextures.shapeGeometry_;
        const bool useShapeReceiver = entity == perAxisCanvasEntity_ &&
                                      mainCanvasSunShadow_ != nullptr &&
                                      shapeGeometry.samplesValid();
        const bool glitchSource =
            entity == perAxisCanvasEntity_ && cardinalGlitchPresentationActive_;
        ShaderProgram *lightingProgram =
            useShapeReceiver ? (glitchSource ? shapeGlitchSourceProgram_ : shapeProgram_)
                             : (glitchSource ? glitchSourceProgram_ : program_);
        lightingProgram->use();
        frameData_.normalOptions_.x = entity == perAxisCanvasEntity_ ? 1 : 0;
        frameData_.normalOptions_.y =
            entity == perAxisCanvasEntity_ && cardinalSurfaceLightingEligible_ ? 1 : 0;
        IR_ASSERT(
            entity != perAxisCanvasEntity_ || sunShadowProducer_ == nullptr ||
                sunShadowProducer_->cardinalSurfaceLightingEligible_ ==
                    (frameData_.normalOptions_.y != 0 && !glitchSource),
            "COMPUTE_SUN_SHADOW's cardinal-surface skip disagrees with this frame's lighting "
            "skip; the canvas sun-shadow texture would be sampled unwritten"
        );
        frameData_.shapeReceiverOptions_ = useShapeReceiver
                                               ? ivec4(
                                                     shapeGeometry.frameData_.shapeCount,
                                                     shapeGeometry.frameData_.finiteCoverage,
                                                     shapeGeometry.frameData_.smoothYawEnabled,
                                                     0
                                                 )
                                               : ivec4(0);
        const C_CanvasCamera *canvasCamera = canvasCameraOrNull(entity);
        frameData_.detachedViewToWorld_ =
            canvasCamera != nullptr ? canvasCamera->rotation_ : worldViewToWorld_;
        frameDataBuf_->subData(0, sizeof(FrameDataLightingToTrixel), &frameData_);
        if (useShapeReceiver) {
            IRPrefab::detail::bindShapeReceiverOwnership(shapeGeometry);
        }

        // Author THIS canvas's voxel frame data so the Lambert + sky terms read
        // its own visible-triplet world normals and isDetachedCanvas flag, not
        // whatever canvas STAGE_1 left resident. No-op for a pure-SDF
        // canvas with no voxel pool.
        authorIteratingCanvasVoxelFrame(
            scratchVoxelFrame_,
            voxelFrameDataBuf_,
            entity,
            canvasTextures
        );

        const bool sourceFaces =
            canvasTextures.renderedSampleLayout_ == TrixelSampleLayout::SOURCE_FACES;
        if (sourceFaces) {
            if (voxelActiveMaskBuf_ == nullptr) {
                voxelActiveMaskBuf_ = IRRender::getNamedResource<Buffer>("VoxelActiveMaskBuffer");
            }
            scratchVoxelFrame_.isDetachedCanvas_ = 2.0f;
            voxelFrameDataBuf_->subData(0, sizeof(scratchVoxelFrame_), &scratchVoxelFrame_);
            canvasTextures.sourceFaces_.second->bindBase(
                BufferTarget::SHADER_STORAGE,
                kBufferIndex_SourceVoxelFaces
            );
        }

        // Relaxed archetype: sun-shadow + light-volume are optional, so
        // a detached re-voxelize canvas (which has neither) can still be lit.
        // Per-canvas component if present, else the main canvas's as an inert
        // placeholder — the shader's isDetachedCanvas branch forces shadow = 1.0
        // and disables the light volume for it, so the placeholders are never
        // sampled; they exist only to satisfy Metal's bound-slot requirement.
        auto shadowOpt = IREntity::getComponentOptional<C_CanvasSunShadow>(entity);
        auto lightVolumeOpt = IREntity::getComponentOptional<C_CanvasLightVolume>(entity);
        const C_CanvasSunShadow *shadow =
            shadowOpt.has_value() ? shadowOpt.value() : mainCanvasSunShadow_;
        const C_CanvasLightVolume *lightVolume =
            lightVolumeOpt.has_value() ? lightVolumeOpt.value() : mainCanvasLightVolume_;

        // Sub-scope: the main-canvas lighting dispatch only. The braces
        // bound the TIMER, not the GPU bindings — image/buffer binds are global
        // state and stay resident for the per-axis dispatches below.
        {
            GpuSubStageScope lightingScope("lightingToTrixel");
            canvasTextures.getTextureColors()
                ->bindAsImage(0, TextureAccess::READ_WRITE, TextureFormat::RGBA8);
            canvasTextures.getTextureDistances()
                ->bindAsImage(1, TextureAccess::READ_ONLY, TextureFormat::R32I);
            ao.getTexture()->bindAsImage(2, TextureAccess::READ_ONLY, TextureFormat::RGBA8);
            // Texture/image unit layout (must match GLSL + MSL):
            //   3: paletteLUT (sampler2D; source-output GLSL also uses image2D 3)
            //   4: canvasSunShadow (image2D, R/O)
            //   5: lightVolume (sampler3D)
            // OpenGL sampler and image units are separate namespaces. Metal
            // flattens them into a shared setTexture slot space, so all three slots must be
            // unique across both kinds.
            paletteLUT_->bind(3);
            // Metal requires every setTexture slot to be populated (it does not
            // default-bind a null slot). `shadow` is the per-canvas component when
            // present, else the main canvas's as an inert placeholder — the main canvas
            // always carries C_CanvasSunShadow when LIGHTING_TO_TRIXEL is registered.
            IR_ASSERT(
                shadow != nullptr,
                "Metal requires slot 4 bound — main canvas must carry C_CanvasSunShadow "
                "when LIGHTING_TO_TRIXEL iterates"
            );
            if (shadow != nullptr) {
                shadow->getTexture()
                    ->bindAsImage(4, TextureAccess::READ_ONLY, TextureFormat::RGBA8);
            }
            // `getReadTexture()` returns whichever ping-pong texture
            // the GPU light-volume producer last wrote to, so this
            // sampler always sees the latest dilation result.
            // Null only when NEITHER this canvas nor the main canvas carries
            // C_CanvasLightVolume — no in-tree creation is in that state (every
            // one whose LIGHTING_TO_TRIXEL archetype is non-empty puts the
            // component on the main canvas). If you author one, note that slots
            // 5/7 then go unbound here and the chunk-occlusion cull's Hi-Z
            // sampler loop (units 0-11) leaves a texture2d<int> mip in
            // slot 7 against this shader's texture3d<float> declaration. Benign
            // today — the slot is read only on the has-SPOT path, unreachable
            // without a light volume — and verified clean on Metal, but it is
            // the reason not to start reading slot 7 unconditionally.
            if (lightVolume != nullptr) {
                lightVolume->getReadTexture()->bind(5);
                // Winning-light ID volume (image unit 7). Bound every tick so
                // Metal's slot table is populated; only fetched on the has-SPOT
                // path. Stays resident across the per-axis dispatches below —
                // because nothing binds unit 7, as sampler OR image, between this
                // dispatch and them (Metal evicts the sibling table per unit, so
                // a sampler bind at 7 would drop this image) — which is
                // how per-axis canvases get spot cones too.
                lightVolume->getIdReadTexture()
                    ->bindAsImage(7, TextureAccess::READ_ONLY, TextureFormat::RGBA8);
            }
            // Entity-id image (unit 6, R/O): the lighting shader reads it ONLY to
            // recover the fog cut-face flag (bit 29) and force those faces fully lit
            // for lit cross-sections. Bound every tick so Metal's slot
            // table is populated; the per-axis dispatch below leaves it resident —
            // because nothing binds unit 6, as sampler OR image, in between (same
            // cross-kind eviction rule as unit 7 above) — and its
            // perAxisRoute != 0 skips the read.
            canvasTextures.getTextureEntityIds()
                ->bindAsImage(6, TextureAccess::READ_ONLY, TextureFormat::RG32UI);
            if (glitchSource) {
                canvasTextures.glitchSourceLitColors_.second->bindAsImage(
                    kGlitchSourceImageUnit,
                    TextureAccess::WRITE_ONLY,
                    TextureFormat::RGBA8
                );
            }
            frameDataBuf_->bindBase(BufferTarget::UNIFORM, kBufferIndex_FrameDataLightingToTrixel);
            voxelFrameDataBuf_->bindBase(
                BufferTarget::UNIFORM,
                kBufferIndex_FrameDataVoxelToCanvas
            );
            sunFrameDataBuf_->bindBase(BufferTarget::UNIFORM, kBufferIndex_FrameDataSun);
            // The two light-volume buffers are GLOBAL, not per-canvas:
            // COMPUTE_LIGHT_VOLUME re-uploads them once per canvas, so by the time
            // this system runs they hold only the LAST processed canvas's has-SPOT
            // gate (`worldOriginVoxel.w`) and light list. The spot-cone read here
            // therefore assumes at most one rendered C_CanvasLightVolume canvas
            // seeds a SPOT — guarded in COMPUTE_LIGHT_VOLUME::endTick via
            // `detail::lightVolumeGlobalBufferSafe`. `.xyz` is the camera
            // anchor, identical for every canvas in a frame, so it was always safe.
            // Multi-canvas + SPOT needs per-canvas storage.
            lightVolumeParamsBuf_->bindBase(BufferTarget::UNIFORM, kBufferIndex_LightVolumeParams);
            // Light list (SSBO slot 4) for the spot-cone factor. SSBO and
            // image bindings are independent namespaces on both backends, so slot 4
            // here does not collide with the image-unit-4 sun-shadow texture. Stays
            // resident across the per-axis dispatches (they never rebind slot 4).
            lightSourceBuf_->bindBase(BufferTarget::SHADER_STORAGE, kBufferIndex_LightSourceBuffer);
            // Sun-depth map (slot 28) for the opt-in detached world-receive path
            // for detached world receive. Bound every tick — the shader declares the SSBO
            // unconditionally (Metal kernel arg); only a world-placed detached solid
            // reads it. Persists across the per-axis lighting dispatches below (they
            // only rebind the colour/dist/AO/sun-shadow images).
            if (sunShadowDepthMap_ != nullptr) {
                sunShadowDepthMap_->bindBase(
                    BufferTarget::SHADER_STORAGE,
                    kBufferIndex_SunShadowDepthMap
                );
            }

            const int groupsX = IRMath::divCeil(canvasTextures.size_.x, kLightingToTrixelGroupSize);
            const int rows = sourceFaces ? IRMath::divCeil(
                                               static_cast<int>(canvasTextures.sourceFaceCapacity_),
                                               canvasTextures.size_.x
                                           )
                                         : canvasTextures.size_.y;
            const int groupsY = IRMath::divCeil(rows, kLightingToTrixelGroupSize);
            IRRender::device()->dispatchCompute(groupsX, groupsY, 1);
            if (sourceFaces) {
                IRRender::device()->memoryBarrier(BarrierType::SHADER_STORAGE);
                scratchVoxelFrame_.isDetachedCanvas_ = 1.0f;
                voxelFrameDataBuf_->subData(0, sizeof(scratchVoxelFrame_), &scratchVoxelFrame_);
                IRRender::device()->dispatchCompute(
                    groupsX,
                    IRMath::divCeil(canvasTextures.size_.y, kLightingToTrixelGroupSize),
                    1
                );
            }
            IRRender::device()->memoryBarrier(BarrierType::SHADER_IMAGE_ACCESS);
        }

        if (entity == perAxisCanvasEntity_) {
            cardinalSurfaceLightingReady_ = cardinalSurfaceLightingEligible_;
            cardinalGlitchSourceReady_ = cardinalGlitchPresentationActive_;
        }
        if (sourceFaces) {
            IRRender::device()->memoryBarrier(BarrierType::SHADER_STORAGE);
            voxelActiveMaskBuf_->bindBase(
                BufferTarget::SHADER_STORAGE,
                kBufferIndex_VoxelActiveMask
            );
        }

        // Preserve both cell and overflow albedo for eligible presentation
        // lighting; otherwise relight both stores in place before scatter.
        if (entity == perAxisCanvasEntity_ && perAxisCanvases_ != nullptr &&
            perAxisCanvases_->isAllocated() && shadow != nullptr) {
            if (perAxisSurfaceLightingEligible_) {
                // Surface shading consumes albedo later in the fragment stage,
                // but overflow records still need the contact-AO carrier that
                // scatter forwards to that stage.
                dispatchOverflowLighting(*perAxisCanvases_, true);
                program_->use();
                perAxisSurfaceLightingReady_ = true;
            } else {
                program_->use();
                dispatchPerAxisLighting(*perAxisCanvases_, canvasTextures, ao, *shadow);
            }
        }
        if (useShapeReceiver) {
            IRPrefab::detail::restoreShapeReceiver(
                *shapeReceiverFallbackBuf_,
                shapeProducerFrameBuf_,
                animationParamsBuf_
            );
        }
    }

    // Light each per-axis canvas in place. The palette LUT (3) and the shared
    // light volume (5) plus all four UBOs stay bound from the main pass; only the
    // per-axis colour/distance/AO/sun-shadow images and the perAxisRoute selector
    // change. perAxisRoute is restored to 0 on exit.
    void dispatchPerAxisLighting(
        C_PerAxisTrixelCanvases &axes,
        const C_TriangleCanvasTextures &mainTextures,
        const C_CanvasAOTexture &mainAO,
        const C_CanvasSunShadow &mainShadow
    ) {
        // Cell and overflow relight share per-axis frame state but have separate
        // GPU timing rows.
        {
            IRPrefab::PerAxisCanvas::LightingRouteScope route(
                voxelFrameDataBuf_,
                voxelCompactedBuf_,
                voxelIndirectBuf_,
                axes.size_,
                mainTextures.size_
            );
            {
                GpuSubStageScope perAxisScope("lightingPerAxis");
                IRPrefab::PerAxisCanvas::dispatchPerAxisCells(axes, [&](int axis) {
                    auto &tex = axes.axes_[axis];
                    tex.colors_.second
                        ->bindAsImage(0, TextureAccess::READ_WRITE, TextureFormat::RGBA8);
                    tex.distances_.second
                        ->bindAsImage(1, TextureAccess::READ_ONLY, TextureFormat::R32I);
                    tex.ao_.second->bindAsImage(2, TextureAccess::READ_ONLY, TextureFormat::RGBA8);
                    tex.sunShadow_.second
                        ->bindAsImage(4, TextureAccess::READ_ONLY, TextureFormat::RGBA8);
                });
                // One barrier after the 3 independent per-axis dispatches (each
                // axis writes its own colour image texture in place — disjoint
                // outputs, so dispatch order doesn't matter) so they overlap on
                // the GPU instead of serializing per axis.
                IRRender::device()->memoryBarrier(BarrierType::SHADER_IMAGE_ACCESS);
            }
            // relight the entries appended albedo-only by the overflow lane,
            // at their recovered world pos, while the sun-depth map (slot 28) + light
            // volume are still bound from the cell pass above. Switches the compute
            // program; the caller leaves the ordinary lighting kernel active.
            dispatchOverflowLighting(axes, false);
            program_->use();
        }
        // Restore slot 8 to the pool's active mask. dispatchOverflowLighting
        // bindBase'd the overflow scratch over kBufferIndex_OverflowLightingScratch,
        // which ALIASES kBufferIndex_VoxelActiveMask — the named
        // VoxelActiveMaskBuffer binds once at creation and is sticky thereafter,
        // so without this restore the steal is permanent: when the per-axis
        // canvases release at the cardinal return, the freed scratch dangles in
        // the slot (the segfault) and, once destruction scrubs the
        // binding, the compact reads an unbound active mask and culls every
        // voxel — the empty-scene-at-cardinal-after-rotation regression.
        if (voxelActiveMaskBuf_ == nullptr) {
            voxelActiveMaskBuf_ = IRRender::getNamedResource<Buffer>("VoxelActiveMaskBuffer");
        }
        voxelActiveMaskBuf_->bindBase(BufferTarget::SHADER_STORAGE, kBufferIndex_VoxelActiveMask);
        // Restore the main-canvas image bindings the loop overwrote. This is the
        // critical one: LIGHTING_TO_TRIXEL is the last image-binding compute stage,
        // so without this the freed per-axis textures linger in the persistent
        // Metal image-binding table and dangle when release() frees them at the
        // next cardinal frame — the mid-rotation crash. Same restore
        // discipline as the other per-axis lighting passes.
        mainTextures.getTextureColors()
            ->bindAsImage(0, TextureAccess::READ_WRITE, TextureFormat::RGBA8);
        mainTextures.getTextureDistances()
            ->bindAsImage(1, TextureAccess::READ_ONLY, TextureFormat::R32I);
        mainAO.getTexture()->bindAsImage(2, TextureAccess::READ_ONLY, TextureFormat::RGBA8);
        mainShadow.getTexture()->bindAsImage(4, TextureAccess::READ_ONLY, TextureFormat::RGBA8);
    }

    // Relight the overflow entries that were appended
    // albedo-only. A bounded compute dispatch over the
    // overflow list recovers each entry's world pos + face normal and rewrites
    // its stored colour with the same world sample the per-axis cells got
    // (sun cascade + light volume + Lambert + bounded contact AO); the unchanged
    // framebuffer scatter then draws LIT slivers. In the surface-lighting route,
    // the same kernel writes only the packed AO carrier and leaves albedo intact.
    // Reuses every resource the cell pass bound —
    // sun-depth map (28), light volume (5), light list (4), and the four UBOs —
    // adding only the overflow scratch at kBufferIndex_OverflowLightingScratch (a
    // buffer slot dead during lighting; slot 28 holds the sun-depth map). Runs
    // only while rotating (per-axis canvases allocated), so yaw-0 is byte-identical.
    void dispatchOverflowLighting(C_PerAxisTrixelCanvases &axes, bool aoOnly) {
        if (overflowLightingDisabled_ || axes.overflowCap_ <= 0 ||
            axes.winnerIds_.second == nullptr) {
            return;
        }
        // Sub-scope — opened after the early-return so the row only
        // samples when the dispatch actually runs (a scope with no enclosed
        // encoder never resolves its pair).
        GpuSubStageScope overflowScope("lightingOverflow");
        overflowLightingProgram_->use();
        // The kernel indexes entries + the ctrl-block count via overflowScratchLayout
        // read from the voxel-frame UBO (slot 7). Only VOXEL_TO_TRIXEL_STAGE_1 sets
        // that field, and this system re-authors the shared UBO per canvas,
        // so it reads back zero here — republish it from the canvas's own scratch
        // offsets before the dispatch (matches the ivec4 order the store uploads).
        const ivec4 overflowLayout = axes.overflowScratchLayout();
        voxelFrameDataBuf_->subData(
            offsetof(FrameDataVoxelToCanvas, overflowScratchLayout_),
            sizeof(ivec4),
            &overflowLayout
        );
        if (aoOnly) {
            const int overflowAoOnly = 1;
            voxelFrameDataBuf_->subData(
                offsetof(FrameDataVoxelToCanvas, perAxisStoreFrame_) + 3 * sizeof(int),
                sizeof(overflowAoOnly),
                &overflowAoOnly
            );
        }
        if (crossAxisContactDisabled_) {
            const int diagnosticPerAxisRoute = 3;
            voxelFrameDataBuf_->subData(
                offsetof(FrameDataVoxelToCanvas, perAxisRoute_),
                sizeof(diagnosticPerAxisRoute),
                &diagnosticPerAxisRoute
            );
        }
        // Whole-buffer bind; the kernel offsets into it via overflowScratchLayout.
        axes.winnerIds_.second->bindBase(
            BufferTarget::SHADER_STORAGE,
            kBufferIndex_OverflowLightingScratch
        );
        for (int axis = 0; axis < C_PerAxisTrixelCanvases::kAxisCount; ++axis) {
            const int imageSlot = IRPlatform::kIsOpenGL ? 4 + axis : 10 + axis;
            axes.axes_[axis].distances_.second->bindAsImage(
                imageSlot,
                TextureAccess::READ_ONLY,
                TextureFormat::R32I
            );
        }
        IRRender::device()->dispatchComputeIndirect(
            axes.cellIndirectArgs_.second,
            kOverflowLightingDispatchArgsOffsetBytes
        );
        IRRender::device()->memoryBarrier(BarrierType::SHADER_STORAGE);
        if (aoOnly) {
            const int restoreOverflowAoOnly = 0;
            voxelFrameDataBuf_->subData(
                offsetof(FrameDataVoxelToCanvas, perAxisStoreFrame_) + 3 * sizeof(int),
                sizeof(restoreOverflowAoOnly),
                &restoreOverflowAoOnly
            );
        }
        if (crossAxisContactDisabled_) {
            const int restoreOverflowRoute = aoOnly ? 0 : 1;
            voxelFrameDataBuf_->subData(
                offsetof(FrameDataVoxelToCanvas, perAxisRoute_),
                sizeof(restoreOverflowRoute),
                &restoreOverflowRoute
            );
        }
        if (IRPlatform::kIsOpenGL) {
            if (mainCanvasSunShadow_ != nullptr) {
                mainCanvasSunShadow_->getTexture()
                    ->bindAsImage(4, TextureAccess::READ_ONLY, TextureFormat::RGBA8);
            }
            if (mainCanvasTextures_ != nullptr) {
                mainCanvasTextures_->getTextureEntityIds()
                    ->bindAsImage(6, TextureAccess::READ_ONLY, TextureFormat::RG32UI);
            }
        } else if (mainCanvasTextures_ != nullptr) {
            for (int slot = 10; slot <= 12; ++slot) {
                mainCanvasTextures_->getTextureDistances()
                    ->bindAsImage(slot, TextureAccess::READ_ONLY, TextureFormat::R32I);
            }
        }
    }

    void beginTick() {
        litCanvasCheck_.beginPass();
        cardinalSurfaceLightingEligible_ = false;
        cardinalSurfaceLightingReady_ = false;
        cardinalGlitchPresentationActive_ = false;
        cardinalGlitchSourceReady_ = false;
        const SystemId sunShadowId = findSystem(COMPUTE_SUN_SHADOW);
        sunShadowProducer_ = sunShadowId != kNullSystemId
                                 ? getSystemParams<System<COMPUTE_SUN_SHADOW>>(sunShadowId)
                                 : nullptr;
        perAxisSurfaceLightingEligible_ = false;
        perAxisSurfaceLightingReady_ = false;
        surfaceFogRoute_ = IRPrefab::PerAxisSurfaceLighting::SurfaceFogRoute::NONE;
        mainCanvasFog_ = nullptr;
        if (animationParamsBuf_ == nullptr && findSystem(SHAPES_TO_TRIXEL) != kNullSystemId) {
            animationParamsBuf_ = IRRender::getNamedResource<Buffer>("AnimationParamsBuffer");
            shapeProducerFrameBuf_ = IRRender::getNamedResource<Buffer>("ShapesFrameDataBuffer");
            shapeReceiverFallbackBuf_ = IRRender::getNamedResource<Buffer>("ShapeReceiverFallback");
        }
        // Resolve the baked sun-depth map once (created by BAKE_SUN_SHADOW_MAP,
        // registered ahead of LIGHTING_TO_TRIXEL). Lazy single-init: the resolve
        // is deferred to beginTick so BAKE_SUN_SHADOW_MAP has already registered
        // the resource by the time LIGHTING_TO_TRIXEL first runs. getNamedResource
        // asserts on a missing key — a pipeline without the bake is a config error,
        // not a graceful fallback (all 13 registered pipelines co-register both
        // systems under the same !noLighting_ guard).
        if (sunShadowDepthMap_ == nullptr) {
            sunShadowDepthMap_ = IRRender::getNamedResource<Buffer>("SunShadowDepthMap");
        }
        // Modes above SHADOW (PER_AXIS_ID / PER_AXIS_ORIGIN / UNLIT) belong to
        // other passes — the lighting shader's overlay fallback would otherwise
        // misread them as SHADOW. UNLIT additionally disables the modulation
        // itself so raw rasterized colors flow through for instrumentation.
        const int overlayMode = static_cast<int>(IRRender::getDebugOverlay());
        frameData_.lightingEnabled_ =
            overlayMode == static_cast<int>(IRRender::DebugOverlayMode::UNLIT) ? 0 : 1;
        frameData_.lightVolumeEnabled_ = 1;
        frameData_.debugOverlayMode_ =
            (overlayMode <= static_cast<int>(IRRender::DebugOverlayMode::SHADOW) ||
             overlayMode == static_cast<int>(IRRender::DebugOverlayMode::NORMALS) ||
             overlayMode == static_cast<int>(IRRender::DebugOverlayMode::RECEIVER_POSITION))
                ? overlayMode
                : 0;
        if (overlayMode == static_cast<int>(IRRender::DebugOverlayMode::SURFACE_SHADOW))
            frameData_.debugOverlayMode_ = static_cast<int>(IRRender::DebugOverlayMode::SHADOW);
        frameData_.hdrEnabled_ = IRRender::getHDREnabled() ? 1 : 0;
        frameData_.exposure_ = IRRender::getExposure();
        frameData_.skyIntensity_ = IRRender::getSkyIntensity();
        const vec3 sc = IRRender::getSkyColor();
        frameData_.skyColor_ = vec4(sc, 0.0f);
        worldViewToWorld_ = IRPrefab::Camera::getRotationQuat();
        frameData_.detachedViewToWorld_ = worldViewToWorld_;

        // Resolve the main canvas + its per-axis voxel canvases, plus
        // its voxel-frame inputs and sun-shadow / light-volume placeholders for
        // the relaxed multi-lit-canvas archetype. beginTick lookups are
        // once-per-frame, not the per-entity footgun.
        perAxisCanvasEntity_ = IRRender::getCanvas("main");
        perAxisCanvases_ = nullptr;
        mainCanvasSunShadow_ = nullptr;
        mainCanvasLightVolume_ = nullptr;
        mainCanvasAO_ = nullptr;
        if (perAxisCanvasEntity_ != IREntity::kNullEntity) {
            auto perAxis =
                IREntity::getComponentOptional<C_PerAxisTrixelCanvases>(perAxisCanvasEntity_);
            if (perAxis.has_value()) {
                perAxisCanvases_ = perAxis.value();
            }
            // Sun-shadow + light-volume placeholders are LIGHTING-specific (AO
            // needs neither), so resolve them here; the shared 3-component voxel-
            // frame inputs come from resolveMainCanvasVoxelFrameInputs below.
            auto shadow = IREntity::getComponentOptional<C_CanvasSunShadow>(perAxisCanvasEntity_);
            auto lv = IREntity::getComponentOptional<C_CanvasLightVolume>(perAxisCanvasEntity_);
            auto ao = IREntity::getComponentOptional<C_CanvasAOTexture>(perAxisCanvasEntity_);
            if (shadow.has_value())
                mainCanvasSunShadow_ = shadow.value();
            if (lv.has_value())
                mainCanvasLightVolume_ = lv.value();
            if (ao.has_value())
                mainCanvasAO_ = ao.value();
            auto fog = IREntity::getComponentOptional<C_CanvasFogOfWar>(perAxisCanvasEntity_);
            if (fog.has_value())
                mainCanvasFog_ = fog.value();
        }
        resolveMainCanvasVoxelFrameInputs(
            perAxisCanvasEntity_,
            &mainCanvasTextures_,
            &mainVoxelPool_,
            &mainCanvasRotation_
        );
        const auto surfaceRoute = IRPrefab::PerAxisSurfaceLighting::resolveRoute(
            perAxisCanvasEntity_,
            mainCanvasTextures_,
            mainCanvasAO_,
            mainCanvasSunShadow_,
            mainCanvasLightVolume_,
            mainVoxelPool_,
            perAxisCanvases_,
            mainCanvasFog_
        );
        cardinalSurfaceLightingEligible_ = surfaceRoute.cardinal_;
        perAxisSurfaceLightingEligible_ = surfaceRoute.perAxis_;
        cardinalGlitchPresentationActive_ = surfaceRoute.cardinalGlitch_;
        surfaceFogRoute_ = surfaceRoute.fog_;
        if (cardinalGlitchPresentationActive_) {
            auto &textures = const_cast<C_TriangleCanvasTextures &>(*mainCanvasTextures_);
            ensureGlitchSourcePrograms();
            ensureGlitchPresentationImages(textures);
        }
        if (surfaceFogRoute_ == IRPrefab::PerAxisSurfaceLighting::SurfaceFogRoute::COMPOSE &&
            (cardinalSurfaceLightingEligible_ || perAxisSurfaceLightingEligible_)) {
            fogSurfaceObserversBuf_
                ->subData(0, sizeof(FrameDataFogObservers), &mainCanvasFog_->observers_);
        }
    }

    /// True once this frame's surface-lit main canvas samples are left
    /// unfogged for the composite.
    bool surfaceFogComposed() const {
        return surfaceFogRoute_ == IRPrefab::PerAxisSurfaceLighting::SurfaceFogRoute::COMPOSE &&
               (cardinalSurfaceLightingReady_ || perAxisSurfaceLightingReady_);
    }

    // Restore the main world canvas's voxel frame data so FOG_TO_TRIXEL /
    // TRIXEL_TO_FRAMEBUFFER (which run after lighting and read the shared voxel
    // UBO) see the world frame even when a detached re-voxelize canvas authored
    // its own above. Byte-identical render output for single-lit-canvas
    // scenes (cullIso, the only field buildVoxelFrameData omits, is unused
    // downstream).
    void endTick() {
        if (litCanvasCheck_.endPassShouldWarn()) {
            IRE_LOG_WARN(
                "LIT-CANVAS: LightingToTrixel is registered but no canvas carries "
                "C_TriangleCanvasTextures + C_TrixelCanvasRenderBehavior + C_CanvasAOTexture, "
                "so the world renders unlit. Attach C_CanvasAOTexture, C_CanvasSunShadow, "
                "C_CanvasLightVolume and C_TrixelCanvasRenderBehavior to the main canvas, or "
                "drop the lit stages."
            );
        }
        restoreMainCanvasVoxelFrame(
            scratchVoxelFrame_,
            voxelFrameDataBuf_,
            mainCanvasTextures_,
            mainVoxelPool_,
            mainCanvasRotation_
        );
    }

    static SystemId create() {
        IRRender::createNamedResource<ShaderProgram>(
            "LightingToTrixelProgram",
            std::vector{ShaderStage{IRRender::kFileCompLightingToTrixel, ShaderType::COMPUTE}}
        );
        IRRender::createNamedResource<ShaderProgram>(
            "LightingToTrixelShapesProgram",
            std::vector{ShaderStage{IRRender::kFileCompLightingToTrixelShapes, ShaderType::COMPUTE}}
        );
        // overflow-face relight kernel, dispatched at the tail of the
        // per-axis lighting (see dispatchOverflowLighting).
        IRRender::createNamedResource<ShaderProgram>(
            "LightOverflowFacesProgram",
            std::vector{ShaderStage{IRRender::kFileCompLightOverflowFaces, ShaderType::COMPUTE}}
        );
        IRRender::createNamedResource<Buffer>(
            "LightingToTrixelFrameData",
            nullptr,
            sizeof(FrameDataLightingToTrixel),
            BUFFER_STORAGE_DYNAMIC,
            BufferTarget::UNIFORM,
            kBufferIndex_FrameDataLightingToTrixel
        );
        IRRender::createNamedResource<Texture2D>(
            "PaletteLUT_Nearest",
            TextureKind::TEXTURE_2D,
            256,
            16,
            TextureFormat::RGBA8,
            TextureWrap::CLAMP_TO_EDGE,
            TextureFilter::NEAREST
        );
        IRRender::createNamedResource<Texture2D>(
            "PaletteLUT_Linear",
            TextureKind::TEXTURE_2D,
            256,
            16,
            TextureFormat::RGBA8,
            TextureWrap::CLAMP_TO_EDGE,
            TextureFilter::LINEAR
        );

        // Upload default LUT: cool-shadow (x=0) → full-white (x=255) gradient.
        // Same data for both filter variants; the difference is sampling mode.
        {
            std::array<std::uint8_t, 256 * 16 * 4> data{};
            for (int row = 0; row < 16; ++row) {
                for (int col = 0; col < 256; ++col) {
                    const float t = static_cast<float>(col) / 255.0f;
                    const std::size_t idx = static_cast<std::size_t>(row * 256 + col) * 4;
                    data[idx + 0] = static_cast<std::uint8_t>((0.15f + 0.85f * t) * 255.0f);
                    data[idx + 1] = static_cast<std::uint8_t>((0.20f + 0.80f * t) * 255.0f);
                    data[idx + 2] = static_cast<std::uint8_t>((0.35f + 0.65f * t) * 255.0f);
                    data[idx + 3] = 255u;
                }
            }
            IRRender::getNamedResource<Texture2D>("PaletteLUT_Nearest")
                ->subImage2D(
                    0,
                    0,
                    256,
                    16,
                    PixelDataFormat::RGBA,
                    PixelDataType::UNSIGNED_BYTE,
                    data.data()
                );
            IRRender::getNamedResource<Texture2D>("PaletteLUT_Linear")
                ->subImage2D(
                    0,
                    0,
                    256,
                    16,
                    PixelDataFormat::RGBA,
                    PixelDataType::UNSIGNED_BYTE,
                    data.data()
                );
        }

        // Relaxed archetype: C_CanvasSunShadow / C_CanvasLightVolume are
        // resolved per canvas via getComponentOptional in the tick (canvas-
        // iteration pattern), NOT required template params — so the detached
        // re-voxelize canvas (AO + directional sun + sky only, no sun-shadow /
        // light-volume) is lit too. The main canvas still carries both.
        SystemId systemId = registerSystem<
            LIGHTING_TO_TRIXEL,
            C_TriangleCanvasTextures,
            C_TrixelCanvasRenderBehavior,
            C_CanvasAOTexture>("LightingToTrixel");
        auto *p = getSystemParams<System<LIGHTING_TO_TRIXEL>>(systemId);
        p->shapeProgram_ =
            IRRender::getNamedResource<ShaderProgram>("LightingToTrixelShapesProgram");
        p->program_ = IRRender::getNamedResource<ShaderProgram>("LightingToTrixelProgram");
        p->overflowLightingProgram_ =
            IRRender::getNamedResource<ShaderProgram>("LightOverflowFacesProgram");
        // A/B kill switch for the lit-vs-albedo overflow screenshots + GPU delta.
        p->overflowLightingDisabled_ = std::getenv("IR_OVERFLOW_LIGHTING_DISABLE") != nullptr;
        p->crossAxisContactDisabled_ = std::getenv("IR_CROSS_AXIS_CONTACT_AO_DISABLE") != nullptr;
        const char *surfaceLighting = std::getenv("IR_PERAXIS_SURFACE_LIGHTING");
        // Creates the switch singleton here, on the main thread. `0` forces the
        // per-face sampled receiver and compute fog lighting, `1` the surface
        // routes; anything else leaves the switch unset (`enabledFor`).
        IRPrefab::PerAxisSurfaceLighting::state();
        if (surfaceLighting != nullptr &&
            (surfaceLighting[0] == '0' || surfaceLighting[0] == '1') &&
            surfaceLighting[1] == '\0') {
            IRPrefab::PerAxisSurfaceLighting::setEnabled(surfaceLighting[0] == '1');
        }
        p->frameDataBuf_ = IRRender::getNamedResource<Buffer>("LightingToTrixelFrameData");
        p->voxelFrameDataBuf_ = IRRender::getNamedResource<Buffer>("SingleVoxelFrameData");
        p->sunFrameDataBuf_ = IRRender::getNamedResource<Buffer>("ComputeSunShadowFrameData");
        // LightVolumeParamsBuffer is created by COMPUTE_LIGHT_VOLUME,
        // which is registered ahead of LIGHTING_TO_TRIXEL in the render
        // pipeline; safe to look up at init time.
        p->lightVolumeParamsBuf_ = IRRender::getNamedResource<Buffer>("LightVolumeParamsBuffer");
        // LightSourceBuffer is also created by COMPUTE_LIGHT_VOLUME (registered
        // ahead of LIGHTING_TO_TRIXEL); safe to resolve here.
        p->lightSourceBuf_ = IRRender::getNamedResource<Buffer>("LightSourceBuffer");
        p->paletteLUT_ = IRRender::getNamedResource<Texture2D>("PaletteLUT_Nearest");
        p->fogSurfaceObserversBuf_ = IRRender::createNamedResource<Buffer>(
                                         "FogSurfaceObservers",
                                         nullptr,
                                         sizeof(FrameDataFogObservers),
                                         BUFFER_STORAGE_DYNAMIC
        )
                                         .second;
        // NOT observer-tagged: the tick owns GpuSubStageScopes, which
        // reuse the observer's timestamp attachment slot.
        return systemId;
    }
};

} // namespace IRSystem

#endif /* SYSTEM_LIGHTING_TO_TRIXEL_H */
