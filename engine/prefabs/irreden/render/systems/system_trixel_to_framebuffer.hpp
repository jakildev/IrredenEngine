#ifndef SYSTEM_TRIXEL_TO_FRAMEBUFFER_H
#define SYSTEM_TRIXEL_TO_FRAMEBUFFER_H

#include <irreden/ir_render.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_constants.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_entity.hpp>
#include <irreden/ir_window.hpp>

#include <irreden/render/camera.hpp>
#include <irreden/render/shape_receiver_bindings.hpp>
#include <irreden/render/systems/system_lighting_to_trixel.hpp>
#include <irreden/render/systems/system_trixel_glitch.hpp>
#include <irreden/render/components/component_detached_canvas.hpp>
#include <irreden/render/components/component_canvas_fog_of_war.hpp>
#include <irreden/render/components/component_canvas_sun_shadow.hpp>
#include <irreden/render/components/component_triangle_canvas_textures.hpp>
#include <irreden/render/components/component_per_axis_trixel_canvases.hpp>
#include <irreden/render/per_axis_canvas.hpp>
#include <irreden/render/canvas_coverage.hpp>
#include <irreden/render/gui_canvas.hpp>
#include <irreden/render/components/component_zoom_level.hpp>
#include <irreden/render/components/component_trixel_framebuffer.hpp>
#include <irreden/render/components/component_texture_scroll.hpp>
#include <irreden/render/components/component_frame_data_trixel_to_framebuffer.hpp>
#include <irreden/render/components/component_trixel_canvas_render_behavior.hpp>
#include <irreden/common/components/component_name.hpp>
#include <irreden/render/gpu_stage_timing.hpp>
#include <irreden/render/gpu_substage_timing.hpp>
#include <irreden/render/gather_filter_diagnostic.hpp>
#include <irreden/ir_profile.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <vector>

using namespace IRComponents;
using namespace IRRender;
using namespace IRMath;

// ADD ABLILITY TO TEXTURE OVER FACES!

namespace IRSystem {

template <> struct System<TRIXEL_TO_FRAMEBUFFER> {
    Buffer *frameDataBuf_ = nullptr;
    Buffer *hoveredIdBuf_ = nullptr;
    Buffer *hoveredIdResetBuf_ = nullptr;
    ShaderProgram *program_ = nullptr;
    ShaderProgram *shapeProbeProgram_ = nullptr;
    Buffer *shapeProbeFrameBuf_ = nullptr;
    Buffer *shapeProbeFallbackBuf_ = nullptr;
    Buffer *shapeProducerFrameBuf_ = nullptr;
    Buffer *animationParamsBuf_ = nullptr;
    Buffer *sunFrameBuf_ = nullptr;
    Buffer *sunDepthBuf_ = nullptr;
    bool shapeProbeEnabled_ = false;
    ShaderProgram *shapeLightingProgram_ = nullptr;
    ShaderProgram *cardinalLightingProgram_ = nullptr;
    ShaderProgram *cardinalLightingFogProgram_ = nullptr;
    bool cardinalLightingEnabled_ = false;
    // The surface routes' samples arrive unfogged; their lit draws fog them
    // against lighting's observer snapshot and `surfaceFog_`'s textures.
    bool surfaceFogEnabled_ = false;
    const C_CanvasFogOfWar *surfaceFog_ = nullptr;
    // TRIXEL_TO_TRIXEL's UBO, which owns the slot the snapshot borrows; null
    // when that system is not registered. Resolved each fog-composing frame.
    Buffer *trixelToTrixelFrameBuf_ = nullptr;
    // The last surface route logged as SURFACE-ROUTE; -1 before the first frame.
    int loggedSurfaceRoute_ = -1;
    System<LIGHTING_TO_TRIXEL> *lighting_ = nullptr;
    System<TRIXEL_GLITCH> *trixelGlitch_ = nullptr;
    bool cardinalGlitchOverrideEnabled_ = false;
    const C_CanvasAOTexture *surfaceAO_ = nullptr;
    const C_CanvasLightVolume *surfaceLightVolume_ = nullptr;
    bool shapeLightingEnabled_ = false;
    // Smooth camera Z-yaw forward-scatter composite. Replaces the
    // single-canvas gather draw on the main canvas while rotating; see
    // drawPerAxisScatter.
    ShaderProgram *scatterProgram_ = nullptr;
    ShaderProgram *scatterPickDepthProgram_ = nullptr;
    ShaderProgram *scatterProbeProgram_ = nullptr;
    ShaderProgram *scatterLightingProgram_ = nullptr;
    ShaderProgram *visibleLightingProgram_ = nullptr;
    ShaderProgram *queryStatsProgram_ = nullptr;
    ShaderProgram *scatterLightingFogProgram_ = nullptr;
    ShaderProgram *visibleLightingFogProgram_ = nullptr;
    ShaderProgram *queryStatsFogProgram_ = nullptr;
    bool scatterProbeEnabled_ = false;
    bool scatterLightingEnabled_ = false;
    bool visibilityPrepassEnabled_ = false;
    bool visibilityStatsEnabled_ = false;
    int visibilityStatsFrameCount_ = 0;
    static constexpr std::size_t kVisibilityCounterCount = 3;
    static constexpr std::size_t kSunQueryCounterCount = 10;
    static constexpr std::size_t kVisibilityProbeWords =
        kVisibilityCounterCount + kSunQueryCounterCount + 1;
    // One uint per pixel, then visibility/query counters and a query-overflow marker.
    // Slot 26 is borrowed from voxel compaction only while these draws run.
    std::unique_ptr<Buffer> visibilityBuffer_;
    std::size_t visibilityPixelCount_ = 0;
    VAO *quadVao_ = nullptr;

    // Smooth camera Z-yaw state. Re-resolved every frame in beginTick,
    // never held across frames (.claude/rules/cpp-ecs.md). Non-null only on the
    // main world canvas AND only while the per-axis trixel canvases are
    // allocated (camera at a non-cardinal residual yaw). When set, the main
    // canvas uses a three-pass depth composite of the X/Y/Z per-axis canvases
    // (see drawPerAxisScatter). At a
    // cardinal these are released, this is null, and the single-canvas gather runs.
    IREntity::EntityId perAxisCanvasEntity_ = IREntity::kNullEntity;
    // The GUI canvas while GUI_CANVAS_TO_SCREEN composites it at screen
    // resolution; kNullEntity when it composites here, into the framebuffer.
    IREntity::EntityId guiCanvasOnScreen_ = IREntity::kNullEntity;
    C_PerAxisTrixelCanvases *perAxisCanvases_ = nullptr;

    // This frame's continuous-zoom placement sample, copied out in beginTick.
    // `zoomFrame_` is meaningful only while `continuousPlacement_` is set.
    bool continuousPlacement_ = false;
    IRMath::CameraRasterPhase zoomFrame_{};

    // Per-axis empty-cell compaction is run in
    // VOXEL_TO_TRIXEL_STAGE_1 (right after the per-axis stores) into the
    // component-owned cell buffers, so both the per-axis compute stages and this
    // system's scatter draw over only occupied cells. This system just consumes
    // those buffers off C_PerAxisTrixelCanvases in drawPerAxisScatter.
    //
    // Voxel-compaction buffers (VOXEL_TO_TRIXEL_STAGE_1's named resources) that
    // own slots 25/26. STAGE_1's single-canvas compact relies on those slots
    // staying bound to these across frames; since the scatter transiently rebinds
    // 25/26 (the cell list), it must restore them afterward — the same discipline
    // STAGE_1's own per-axis path follows. Looked up lazily; null only if no voxel
    // system is registered, in which case no per-axis path runs either, so the
    // restore never fires.
    Buffer *voxelCompactedBuf_ = nullptr;
    Buffer *voxelIndirectBuf_ = nullptr;
    Buffer *voxelEntityIdBuf_ = nullptr;
    // kill switch (same pattern as the sun-splat one): setting
    // IR_PERAXIS_OVERFLOW_DISABLE in the environment skips the overflow entry
    // draw only — the mask/append dispatches still run but nothing consumes
    // them, restoring the cardinal output for A/B triage. Resolved
    // once in create(); default off.
    bool overflowDrawDisabled_ = false;
    // IR_GATHER_FILTER_DIAGNOSTIC, resolved once in create().
    IRRender::GatherFilterDiagnostic gatherFilterDiagnostic_ =
        IRRender::GatherFilterDiagnostic::NEAREST;
    ShaderProgram *hoverResolveProgram_ = nullptr;
    bool scatterHoverPending_ = false;
    struct PresentedPickDraw {
        IREntity::EntityId canvas_ = IREntity::kNullEntity;
        FrameDataTrixelToFramebuffer frameData_{};
        ShaderProgram *program_ = nullptr;
        bool probe_ = false;
        bool surfaceLighting_ = false;
        bool cardinalLighting_ = false;
    };
    std::vector<PresentedPickDraw> presentedPickDraws_;
    FrameDataTrixelToFramebuffer presentedPickScatterFrame_{};
    bool presentedPickHasScatter_ = false;
    // IR_PERAXIS_OVERFLOW_CENSUS=1: after each scatter draw, count the overflow
    // records that own a framebuffer pixel into the run witness. The readback
    // waits for the GPU every frame, so a census run's timings are not a
    // measurement. Resolved once in create(); the program and its counter
    // buffer exist only while it is set.
    bool overflowCensusEnabled_ = false;
    ShaderProgram *overflowCensusProgram_ = nullptr;
    static constexpr std::size_t kOverflowCensusCounters = 4;
    std::unique_ptr<Buffer> overflowCensusBuffer_;
    // The last census logged, so a held pose logs one line and a sweep one per
    // change.
    std::array<std::uint32_t, kOverflowCensusCounters> lastOverflowCensusLogged_{};
    // Armed through IRPrefab::DepthTestedOwner: the depth attachment as the
    // scatter left it, read back before any later draw, for the probe that
    // grades this frame. Stamped with the RENDER tick it was taken on.
    bool scatterDepthCaptureArmed_ = false;
    bool scatterDepthCaptured_ = false;
    std::uint64_t scatterDepthCaptureRenderTick_ = 0;
    ivec2 scatterDepthCaptureSize_ = ivec2(0);
    std::vector<float> scatterDepthCapture_;

    // Leaves the framebuffer unbound; the caller rebinds it.
    void captureScatterDepth(const C_TrixelCanvasFramebuffer &framebuffer) {
        framebuffer.framebuffer_.second->unbind();
        IRRender::device()->finish();
        scatterDepthCaptureSize_ = framebuffer.getResolutionPlusBuffer();
        scatterDepthCapture_.resize(
            static_cast<std::size_t>(scatterDepthCaptureSize_.x) *
            static_cast<std::size_t>(scatterDepthCaptureSize_.y)
        );
        framebuffer.getTextureDepth().getSubImage2D(
            0,
            0,
            scatterDepthCaptureSize_.x,
            scatterDepthCaptureSize_.y,
            PixelDataFormat::DEPTH_COMPONENT,
            PixelDataType::FLOAT32,
            scatterDepthCapture_.data()
        );
        scatterDepthCaptured_ = true;
        scatterDepthCaptureRenderTick_ = IRSystem::getEventTickCount(IRTime::Events::RENDER);
    }

    void resolveScatterHover(
        C_TrixelCanvasFramebuffer &framebuffer,
        C_FrameDataTrixelToFramebuffer &frameData,
        int mode,
        ivec2 cursorPixel = IRRender::mouseMainFramebufferPixel()
    ) {
        if (!hoverResolveProgram_) {
            hoverResolveProgram_ =
                IRRender::createNamedResource<ShaderProgram>(
                    "PerAxisHoverResolve",
                    std::vector{ShaderStage{kFileCompPerAxisHoverResolve, ShaderType::COMPUTE}}
                ).second;
        }
        framebuffer.framebuffer_.second->unbind();
        IRRender::device()->memoryBarrier(BarrierType::ALL);
        framebuffer.framebuffer_.second->getTextureEntityIds().bind(0);
        framebuffer.getTextureDepth().bind(1);
        frameData.frameData_.hoverResolveMode_ = mode;
        frameData.frameData_.mouseFramebufferPixel_ = cursorPixel;
        frameData.updateFrameData(frameDataBuf_);
        hoverResolveProgram_->use();
        IRRender::device()->dispatchCompute(1, 1, 1);
        IRRender::device()->memoryBarrier(BarrierType::SHADER_STORAGE);
        framebuffer.bindFramebuffer();
        program_->use();
    }

    // Runs c_per_axis_overflow_census over the settled lane against the depth
    // the scatter just wrote, and records the counts. Leaves the framebuffer
    // unbound; the caller rebinds it.
    void countOverflowOwners(
        C_TrixelCanvasFramebuffer &framebuffer, const C_PerAxisTrixelCanvases &axes
    ) {
        framebuffer.framebuffer_.second->unbind();
        IRRender::device()->memoryBarrier(BarrierType::ALL);
        const std::size_t counterBytes = kOverflowCensusCounters * sizeof(std::uint32_t);
        IRRender::device()->fillBuffer(overflowCensusBuffer_.get(), counterBytes, 0x00);
        IRRender::device()->memoryBarrier(BarrierType::SHADER_STORAGE);
        axes.axes_[0].distances_.second->bind(0);
        framebuffer.getTextureDepth().bind(1);
        axes.winnerIds_.second->bindRange(
            BufferTarget::SHADER_STORAGE,
            kBufferIndex_PerAxisResolveScratch,
            axes.ctrlOffsetBytes(),
            (C_PerAxisTrixelCanvases::kOverflowControlUints +
             static_cast<std::size_t>(axes.overflowCap_) * kFaceSortRecordWords) *
                sizeof(std::uint32_t)
        );
        overflowCensusBuffer_->bindBase(
            BufferTarget::SHADER_STORAGE,
            kBufferIndex_IndirectDispatchParams
        );
        overflowCensusProgram_->use();
        IRRender::device()->dispatchComputeIndirect(
            axes.cellIndirectArgs_.second,
            kOverflowLightingDispatchArgsOffsetBytes
        );
        IRRender::device()->memoryBarrier(BarrierType::ALL);
        IRRender::device()->finish();
        std::array<std::uint32_t, kOverflowCensusCounters> counts{};
        overflowCensusBuffer_->getSubData(0, counterBytes, counts.data());
        renderRunWitness().recordOverflowCensus(counts[0], counts[1], counts[3], counts[2]);
        if (counts != lastOverflowCensusLogged_) {
            IRE_LOG_INFO(
                "[overflow-census] records {} owners {} interior {} unsampled {}",
                counts[0],
                counts[1],
                counts[3],
                counts[2]
            );
            lastOverflowCensusLogged_ = counts;
        }
        restoreVoxelCompactionSlots();
        program_->use();
    }

    void endTick() {
        if (scatterHoverPending_) {
            auto &framebuffer =
                IREntity::getComponent<C_TrixelCanvasFramebuffer>("mainFramebuffer");
            auto &frameData =
                IREntity::getComponent<C_FrameDataTrixelToFramebuffer>("mainFramebuffer");
            resolveScatterHover(framebuffer, frameData, 1);
        }
        IRRender::publishMouseTrixelPick(hoveredIdBuf_);
    }

    void tick(
        IREntity::EntityId entity,
        const C_TriangleCanvasTextures &triangleCanvasTextures,
        const C_Name &
    ) {
        if (entity == guiCanvasOnScreen_) {
            return;
        }
        // CPU histogram bracket — this system is not observer-tagged.
        IR_PROFILE_SCOPE("trixelToFb");
        auto &framebuffer = IREntity::getComponent<C_TrixelCanvasFramebuffer>("mainFramebuffer");
        auto &frameData = IREntity::getComponent<C_FrameDataTrixelToFramebuffer>("mainFramebuffer");
        vec2 framebufferResolution = vec2(framebuffer.getResolutionPlusBuffer());
        const int effectiveSubdivisions = IRRender::getVoxelRenderEffectiveSubdivisions();
        const IRRender::SubdivisionMode renderMode = IRRender::getSubdivisionMode();
        auto renderBehavior = IREntity::getComponentOptional<C_TrixelCanvasRenderBehavior>(entity);
        const C_TrixelCanvasRenderBehavior behavior =
            renderBehavior.has_value() ? (*renderBehavior.value()) : C_TrixelCanvasRenderBehavior{};
        auto zoomLevel = IREntity::getComponentOptional<C_ZoomLevel>(entity);
        const vec2 baseCanvasZoom =
            behavior.useCameraZoom_
                ? IRRender::getCameraZoom()
                : (zoomLevel.has_value() ? (*zoomLevel.value()).zoom_ : vec2(1.0f));

        const int canvasDensity =
            behavior.applyRenderSubdivisions_ && renderMode != IRRender::SubdivisionMode::NONE
                ? effectiveSubdivisions
                : 1;
        frameData.frameData_.canvasZoomLevel_ = baseCanvasZoom / vec2(canvasDensity);

        const vec2 canvasCameraIso =
            behavior.useCameraPositionIso_ ? IRRender::getEffectiveCameraIso() : vec2(0.0f);
        const vec2 parityOffsetIso = vec2(behavior.parityOffsetIsoX_, behavior.parityOffsetIsoY_);
        frameData.frameData_.cameraTrixelOffset_ =
            (canvasCameraIso + parityOffsetIso) * vec2(canvasDensity);
        const vec2 gatherTranslation = canvasGatherTranslation(
            continuousPlacement_ ? &zoomFrame_ : nullptr,
            behavior,
            canvasCameraIso,
            frameData.frameData_.canvasZoomLevel_,
            canvasDensity
        );
        frameData.frameData_.textureOffset_ = vec2(0);
        frameData.frameData_.distanceOffset_ = 0;
        frameData.frameData_.scatterFbResolution_.w = 0.0f;
        // Main world gather is always WORLD content: the gather clamps it
        // out of the reserved foreground near band (a no-op for in-budget content).
        // Explicit so the persistent mainFramebuffer frame-data (shared with the
        // per-axis scatter path) never carries a stale foreground flag.
        frameData.frameData_.depthPriorityMode_ = 0;
        // No-priority perf fast-path: forward this canvas's stamp so the
        // finalization shader skips the per-fragment entity-id decode read when no
        // voxel in the canvas carries a per-trixel priority (still read for hovered
        // fragments; byte-identical output either way).
        frameData.frameData_.anyPerTrixelPriority_ = triangleCanvasTextures.anyPerTrixelPriority_;
        // The gather displays whatever layout the canvas's producers stored, as
        // the detached and viewport composites do. Voxel canvases on this path
        // are RECTANGULAR; the GUI canvas is LOCAL_TRIANGLES, so each text and
        // widget texel shows as its lattice triangle.
        frameData.frameData_.trixelSampleLayout_ =
            static_cast<int>(triangleCanvasTextures.renderedSampleLayout_);
        frameData.frameData_.gatherFilterDiagnostic_ = IRPrefab::GatherFilter::diagnosticForDraw(
            gatherFilterDiagnostic_,
            behavior.useCameraPositionIso_ && behavior.useCameraZoom_,
            triangleCanvasTextures.renderedSampleLayout_
        );
        const ivec2 logicalCanvasSize =
            IRPrefab::CanvasCoverage::logicalSize(entity, triangleCanvasTextures.size_);
        const vec2 textureSize = vec2(triangleCanvasTextures.size_);
        const vec2 backingScale = textureSize / vec2(logicalCanvasSize);
        const vec2 gatherCenter = framebufferResolution * 0.5f + gatherTranslation;
        const vec2 gatherExtent =
            framebufferResolution * frameData.frameData_.canvasZoomLevel_ * backingScale;
        placeGatherQuad(
            frameData.frameData_,
            framebufferResolution,
            gatherCenter,
            gatherExtent,
            textureSize
        );

        frameData.frameData_.presentedPickEnabled_ = 0;
        if (!behavior.mouseHoverEnabled_) {
            frameData.frameData_.mouseHoveredTriangleIndex_ = vec2(-1000000.0f);
            frameData.frameData_.effectiveSubdivisionsForHover_ = vec2(1.0f);
            frameData.frameData_.showHoverHighlight_ = 0.0f;
        } else {
            // The raw canvas texel, not the triangle-lattice index: the gather
            // gates hover on `floor(displayOrigin)`, so every fragment that
            // displays this texel — and only those — reports its id.
            const ivec2 hoverSubdiv = IRRender::mouseCanvasTexelWorld();
            const float subdiv = static_cast<float>(effectiveSubdivisions);
            frameData.frameData_.mouseHoveredTriangleIndex_ = vec2(hoverSubdiv) / vec2(subdiv);
            frameData.frameData_.effectiveSubdivisionsForHover_ = vec2(subdiv, 0.0f);
            frameData.frameData_.showHoverHighlight_ =
                (IRRender::isHoveredTrixelVisible() ? 1.0f : 0.0f);
        }

        // Smooth camera Z-yaw composite. On the main world canvas
        // while rotating, replace the single cardinal-snapped gather draw with
        // the forward-scatter composite of the per-axis (X/Y/Z) canvases T2
        // populated. Each non-empty canvas cell is scattered as its true
        // deformed face quad into the shared framebuffer depth buffer; the
        // GL_LESS depth test (enabled on framebuffer bind) resolves the nearest
        // face per pixel — that is the composite. The scatter is REPLACE-not-add:
        // the main canvas's cardinal-snapped single-canvas voxels sit at the same
        // world depth as the smooth copies, so drawing both would let depth ties
        // ghost the snapped layer through. Lighting and AO are applied separately.
        if (entity == perAxisCanvasEntity_ && perAxisCanvases_ != nullptr &&
            perAxisCanvases_->isAllocated()) {
            framebuffer.framebuffer_.second->bindWithEntityIds();
            framebuffer.framebuffer_.second->clearEntityIds();
            drawPerAxisScatter(
                frameData,
                *perAxisCanvases_,
                logicalCanvasSize,
                framebufferResolution
            );
            if (overflowCensusEnabled_ && !overflowDrawDisabled_) {
                countOverflowOwners(framebuffer, *perAxisCanvases_);
            }
            if (scatterDepthCaptureArmed_) {
                captureScatterDepth(framebuffer);
            }
            framebuffer.bindFramebuffer();
            if (behavior.mouseHoverEnabled_) {
                presentedPickScatterFrame_ = frameData.frameData_;
                presentedPickHasScatter_ = true;
                resolveScatterHover(framebuffer, frameData, 0);
                scatterHoverPending_ = true;
            }
            // SDF / text gathered beside the scatter composite on its face-free key.
            frameData.frameData_.scatterFbResolution_.w = 1.0f;
            // Fall through (no early return) to the single-canvas gather below:
            // during rotation the main canvas holds only SDF / text / overlay
            // content (its voxel pass is skipped in VOXEL_TO_TRIXEL_STAGE_1), so
            // the gather composites that content by depth alongside the smooth
            // voxels with no double-draw. SDF stays cardinal-snapped during
            // rotation. Restore the main-canvas placement the scatter
            // overwrote with its per-axis zoomEff matrix.
            placeGatherQuad(
                frameData.frameData_,
                framebufferResolution,
                gatherCenter,
                gatherExtent,
                textureSize
            );
        }

        const bool cardinalLighting = cardinalLightingEnabled_ && entity == perAxisCanvasEntity_;
        frameData.frameData_.scatterDebugMode_ =
            cardinalLighting ? (cardinalGlitchOverrideEnabled_ ? 2 : 1) : 0;
        if (cardinalLighting) {
            const auto &voxelFrame = lighting_->scratchVoxelFrame_;
            frameData.frameData_.perAxisBase_ = voxelFrame.trixelCanvasOffsetZ1_;
            frameData.frameData_.detachedResidual_ =
                vec4(voxelFrame.cameraTrixelOffset_, vec2(voxelFrame.voxelRenderOptions_));
            frameData.frameData_.perAxisStoreFrame_.z =
                static_cast<int>(IRMath::rasterYawCardinalIndex(voxelFrame.rasterYaw_));
            frameData.frameData_.visualYaw_ = voxelFrame.rasterYaw_;
            frameData.frameData_.visibleFaceIds_ = voxelFrame.visibleFaceIds_;
        }
        if ((shapeProbeEnabled_ || shapeLightingEnabled_ || cardinalLighting) &&
            entity == perAxisCanvasEntity_)
            frameData.frameData_.detachedDepthAxis_ = IRPrefab::Camera::getRotationQuat();
        frameData.updateFrameData(frameDataBuf_);

        {
            GpuSubStageScope gatherScope(cardinalLighting ? "cardinalSurfaceFb" : "trixelToFb");
            const bool probe = (shapeProbeEnabled_ || shapeLightingEnabled_) &&
                               entity == perAxisCanvasEntity_ &&
                               triangleCanvasTextures.shapeGeometry_.samplesValid();
            ShaderProgram *drawProgram = program_;
            if (probe) {
                bindShapeProbe(triangleCanvasTextures);
                drawProgram = shapeLightingEnabled_ ? shapeLightingProgram_ : shapeProbeProgram_;
                drawProgram->use();
            } else if (cardinalLighting) {
                bindSunShadowResources();
                drawProgram =
                    surfaceFogEnabled_ ? cardinalLightingFogProgram_ : cardinalLightingProgram_;
                drawProgram->use();
            }
            if ((probe && shapeLightingEnabled_) || cardinalLighting) {
                bindSurfaceLightingResources();
                surfaceAO_->getTexture()->bind(4);
            }
            triangleCanvasTextures.bind(0, 1, 2);
            if ((probe && shapeLightingEnabled_) || cardinalLighting) {
                (cardinalGlitchOverrideEnabled_
                     ? triangleCanvasTextures.glitchPresentationOverrides_.second
                     : triangleCanvasTextures.getTextureColors())
                    ->bind(6);
            }
            IRRender::device()->setPolygonMode(PolygonMode::FILL);
            IRRender::device()->drawElements(
                DrawMode::TRIANGLES,
                IRShapes2D::kQuadIndicesLength,
                IndexType::UNSIGNED_SHORT
            );
            IRRender::device()->memoryBarrier(BarrierType::SHADER_STORAGE);
            if (behavior.mouseHoverEnabled_) {
                presentedPickDraws_.push_back(
                    {entity,
                     frameData.frameData_,
                     drawProgram,
                     probe,
                     (probe && shapeLightingEnabled_) || cardinalLighting,
                     cardinalLighting}
                );
            }
            if ((probe && shapeLightingEnabled_) || cardinalLighting)
                restoreSurfaceLightingResources();
            if (probe)
                restoreShapeProbe();
            if (probe || cardinalLighting)
                program_->use();
        }
    }

    // Route witness for harness logs: which surface draws this frame runs and
    // whether they compose fog, written whenever that changes.
    void logSurfaceRoute() {
        using IRPrefab::PerAxisSurfaceLighting::SurfaceFogRoute;
        const SurfaceFogRoute fogRoute =
            lighting_ != nullptr ? lighting_->surfaceFogRoute_ : SurfaceFogRoute::NONE;
        const int route = (cardinalLightingEnabled_ ? 1 : 0) | (scatterLightingEnabled_ ? 2 : 0) |
                          (static_cast<int>(fogRoute) << 2);
        if (route == loggedSurfaceRoute_) {
            return;
        }
        loggedSurfaceRoute_ = route;
        IR_LOG_INFO(
            "SURFACE-ROUTE cardinal={} perAxis={} fog={} fogComposed={}",
            cardinalLightingEnabled_ ? 1 : 0,
            scatterLightingEnabled_ ? 1 : 0,
            fogRoute == SurfaceFogRoute::COMPOSE
                ? "compose"
                : (fogRoute == SurfaceFogRoute::FALLBACK ? "fallback" : "none"),
            surfaceFogEnabled_ ? 1 : 0
        );
    }

    void bindShapeProbe(const C_TriangleCanvasTextures &canvas) {
        IRPrefab::detail::bindShapeReceiver(
            canvas.shapeGeometry_,
            canvas.size_,
            *shapeProbeFrameBuf_
        );
        bindSunShadowResources();
    }

    void bindSunShadowResources() {
        sunFrameBuf_->bindBase(BufferTarget::UNIFORM, kBufferIndex_FrameDataSun);
        sunDepthBuf_->bindBase(BufferTarget::SHADER_STORAGE, kBufferIndex_SunShadowDepthMap);
    }

    void bindSurfaceLightingResources() {
        lighting_->frameDataBuf_->bindBase(
            BufferTarget::UNIFORM,
            kBufferIndex_FrameDataLightingToTrixel
        );
        lighting_->lightVolumeParamsBuf_->bindBase(
            BufferTarget::UNIFORM,
            kBufferIndex_SurfaceLightVolumeParams
        );
        lighting_->lightSourceBuf_->bindBase(
            BufferTarget::SHADER_STORAGE,
            kBufferIndex_LightSourceBuffer
        );
        lighting_->paletteLUT_->bind(3);
        surfaceLightVolume_->getReadTexture()->bind(5);
        auto *lightVolumeId = surfaceLightVolume_->getIdReadTexture();
        lightVolumeId->bindAsImage(7, TextureAccess::READ_ONLY, TextureFormat::RGBA8);
        // GL keeps its image binding; Metal's render encoder reads only the
        // texture table, so the sampler bind must be last in its shared namespace.
        lightVolumeId->bind(7);
        if (surfaceFogEnabled_) {
            bindSurfaceFogResources();
        }
    }

    // The fog-composing lit programs' observer snapshot, fog window and
    // line-of-sight field. The snapshot borrows TRIXEL_TO_TRIXEL's slot.
    void bindSurfaceFogResources() {
        lighting_->fogSurfaceObserversBuf_->bindBase(
            BufferTarget::UNIFORM,
            kBufferIndex_FogSurfaceObservers
        );
        surfaceFog_->getTexture()->bind(kFogSurfaceWindowTextureUnit);
        surfaceFog_->getLosTexture()->bind(kFogSurfaceLineOfSightTextureUnit);
    }

    void restoreSurfaceFogResources() {
        if (trixelToTrixelFrameBuf_ != nullptr) {
            trixelToTrixelFrameBuf_->bindBase(
                BufferTarget::UNIFORM,
                kBufferIndex_FrameDataTrixelToTrixel
            );
        }
    }

    void restoreSurfaceLightingResources() {
        lighting_->voxelFrameDataBuf_->bindBase(
            BufferTarget::UNIFORM,
            kBufferIndex_FrameDataVoxelToCanvas
        );
        // The per-axis store can be released on a later cardinal frame. Leave
        // the persistent Metal texture table pointing at the main canvas AO.
        surfaceAO_->getTexture()->bind(4);
        if (surfaceFogEnabled_) {
            restoreSurfaceFogResources();
        }
    }

    void restoreShapeProbe() {
        IRPrefab::detail::restoreShapeReceiver(
            *shapeProbeFallbackBuf_,
            shapeProducerFrameBuf_,
            animationParamsBuf_
        );
    }

    // Smooth camera Z-yaw forward-scatter composite. See
    // docs/design/per-axis-trixel-canvas-rotation.md §"Mechanism chosen".
    //
    // Each visible voxel face is routed into its axis canvas and stores one cell
    // per face center (atomicMin on the shared world-space
    // `pos3DtoDistance`, so each non-empty cell is the occlusion winner on its
    // view ray). This pass forward-scatters each non-empty cell as its true
    // deformed face quad: instanced over the canvas grid (one instance per
    // cell), the vertex shader recovers the face's world origin from its
    // store-frame iso pixel and depth — an exact integer inverse, non-singular
    // at every yaw (the store frame is a cardinal view; see the design doc's
    // §"Store frame") — then projects the four cube-face
    // corners with pos3DtoPos2DIsoYawed (which IS P(θ)·corner, the deform
    // implicit). The framebuffer GL_LESS depth test (enabled on bind) composites
    // the three canvases per pixel. No gather / parity inverse ⇒ the
    // stripe class cannot occur. Cardinal residualYaw==0 keeps the byte-
    // identical single-canvas gather (this path is taken only while rotating).
    //
    // The per-axis textures are sized to the bounded worst case
    // (IRMath::perAxisTrixelCanvasWorstCaseSize), larger than the
    // main canvas, so the model-matrix zoom is scaled component-wise by
    // perAxisSize / mainSize — one per-axis texel maps to the same screen
    // footprint (and the canvas-center iso origin to screen center) as a
    // main-canvas texel. The vertex shader uses the same canvas→clip mapping
    // the gather did, so the scatter lands at the same scale/position.
    //
    // The draw uses the compacted non-empty cell indices and indirect draw args.
    void drawPerAxisScatter(
        C_FrameDataTrixelToFramebuffer &frameData,
        C_PerAxisTrixelCanvases &axes,
        const ivec2 mainCanvasSize,
        const vec2 framebufferResolution
    ) {
        const IRComponents::PerAxisScatterPlacement placement =
            IRPrefab::PerAxisCanvas::scatterPlacement(
                axes.size_,
                mainCanvasSize,
                framebufferResolution,
                frameData.frameData_.canvasZoomLevel_,
                continuousPlacement_ ? &zoomFrame_ : nullptr
            );
        // VOXEL_TO_TRIXEL_STAGE_1 derived the same placement unless the camera
        // was written between the two systems. A frame whose append rejected
        // overflow faces is drawn at the placement they were tested at, so
        // that after such a write the voxel content shows the pose it was
        // built for; the append then keeps every candidate while the writes
        // continue, and this system's own placement stands.
        if (axes.scatterPlacementDerived_ && axes.scatterPlacement_ != placement) {
            axes.rejectionStandDownFrames_ = C_PerAxisTrixelCanvases::kRejectionStandDownFrames;
        }
        (axes.scatterPlacementTested_ ? axes.scatterPlacement_ : placement)
            .applyTo(frameData.frameData_);
        // The scatter shader reads the framebuffer extent and visibility-pass
        // flags from this shared std140 field.
        const bool visibilityPrepass = visibilityPrepassEnabled_ && scatterLightingEnabled_;
        frameData.frameData_.scatterFbResolution_ = vec4(
            framebufferResolution,
            visibilityPrepass && visibilityStatsEnabled_ ? 1.0f : 0.0f,
            0.0f
        );
        // Per-pixel depth-color debug: evaluate hue from interpolated
        // face-corner world depth in the fragment shader instead of pre-baked
        // per-voxel vColor, eliminating the 4/3-band moiré at non-cardinal yaw.
        frameData.frameData_.depthColorMode_ = IRRender::getDepthColorDebugMode() ? 1 : 0;
        frameData.frameData_.depthColorExtent_ = IRRender::getDepthColorDebugExtent();
        // Composite instrumentation: the scatter shaders false-color by
        // winning axis canvas / recovered origin when the matching overlay mode
        // is active. Depth is untouched, so the visualized winner per pixel is
        // exactly the real composite's winner.
        frameData.frameData_.scatterDebugMode_ = static_cast<int>(IRRender::getDebugOverlay());
        {
            // The timer includes visibility clear, prepass and replay when enabled.
            GpuSubStageScope scatterScope(
                scatterLightingEnabled_ ? "perAxisSurfaceFb" : "perAxisScatter"
            );
            IRRender::device()->setPolygonMode(PolygonMode::FILL);
            if (scatterProbeEnabled_ || scatterLightingEnabled_) {
                bindSunShadowResources();
            }
            if (scatterLightingEnabled_) {
                bindSurfaceLightingResources();
            }
            // Both passes must share the compiled fragment function: independent
            // interpolation rounding can cross a quantized depth boundary.
            ShaderProgram *program =
                visibilityPrepass
                    ? (visibilityStatsEnabled_ ? queryStatsProgram_ : visibleLightingProgram_)
                    : (scatterLightingEnabled_
                           ? scatterLightingProgram_
                           : (scatterProbeEnabled_ ? scatterProbeProgram_ : scatterProgram_));
            (surfaceFogEnabled_ ? surfaceFogTwin(program) : program)->use();
            if (visibilityPrepass) {
                // Order prior shader writes before the API clear reuses this buffer.
                IRRender::device()->memoryBarrier(BarrierType::ALL);
                IRRender::device()->fillBuffer(
                    visibilityBuffer_.get(),
                    (visibilityPixelCount_ + kVisibilityProbeWords) * sizeof(std::uint32_t),
                    0xFF
                );
                IRRender::device()->memoryBarrier(BarrierType::SHADER_STORAGE);
                visibilityBuffer_->bindBase(
                    BufferTarget::SHADER_STORAGE,
                    kBufferIndex_IndirectDispatchParams
                );
                IRRender::device()->setDepthTest(false);
                IRRender::device()->setDepthWrite(false);
                // Bit 0 enables counters; bit 1 selects prepass in the shared fragment program.
                frameData.frameData_.scatterFbResolution_.z =
                    static_cast<float>((visibilityStatsEnabled_ ? 1 : 0) | 2);
                drawPerAxisFaces(frameData, axes, true);
                IRRender::device()->memoryBarrier(BarrierType::SHADER_STORAGE);
                // The framebuffer composite uses depth testing and writes for beauty.
                IRRender::device()->setDepthTest(true);
                IRRender::device()->setDepthWrite(true);
            }
            frameData.frameData_.scatterFbResolution_.z =
                visibilityPrepass && visibilityStatsEnabled_ ? 1.0f : 0.0f;
            drawPerAxisFaces(frameData, axes, scatterLightingEnabled_);
            restoreVoxelCompactionSlots();
            if (scatterLightingEnabled_) {
                restoreSurfaceLightingResources();
            }
            program_->use();
        }
        if (visibilityPrepass && visibilityStatsEnabled_ && visibilityStatsFrameCount_ < 180 &&
            ++visibilityStatsFrameCount_ == 180) {
            // Readback is diagnostic-only; ordinary profiles never wait for it.
            IRRender::device()->memoryBarrier(BarrierType::ALL);
            IRRender::device()->finish();
            std::array<std::uint32_t, kVisibilityProbeWords> counts{};
            visibilityBuffer_->getSubData(
                static_cast<std::ptrdiff_t>(visibilityPixelCount_ * sizeof(std::uint32_t)),
                sizeof(counts),
                counts.data()
            );
            // The shared 0xFF clear starts each wrapping atomic counter at UINT_MAX.
            IR_LOG_INFO(
                "VISIBILITY-PROBE fragments={} retained={} rejected={} pixels={}",
                counts[0] + 1u,
                counts[1] + 1u,
                counts[2] + 1u,
                visibilityPixelCount_
            );
            IR_LOG_INFO(
                "SUN-QUERY-PROBE cascades={} indexed={} candidates={} face_misses={} "
                "shape_candidates={} blocked={} first_blocker_visits={} exhausted={} "
                "incomplete={} outside={} valid={}",
                counts[3] + 1u,
                counts[4] + 1u,
                counts[5] + 1u,
                counts[6] + 1u,
                counts[7] + 1u,
                counts[8] + 1u,
                counts[9] + 1u,
                counts[10] + 1u,
                counts[11] + 1u,
                counts[12] + 1u,
                counts[13] == 0xFFFFFFFFu ? 1 : 0
            );
        }
    }

    void drawPerAxisFaces(
        C_FrameDataTrixelToFramebuffer &frameData, const C_PerAxisTrixelCanvases &axes, bool bindAO
    ) {
        // An overflow draw leaves mode 1 resident; every pass starts with cell records.
        frameData.frameData_.overflowMode_ = 0;
        frameData.updateFrameData(frameDataBuf_);
        // Each axis owns a compacted-list region and GPU-authored indirect draw count.
        Buffer *cellCompacted = axes.cellCompacted_.second;
        Buffer *cellIndirectArgs = axes.cellIndirectArgs_.second;
        const int regionStride = axes.cellRegionStride_;
        for (int axis = 0; axis < C_PerAxisTrixelCanvases::kAxisCount; ++axis) {
            const C_PerAxisTrixelCanvases::AxisTextures &tex = axes.axes_[axis];
            tex.colors_.second->bind(0);
            tex.distances_.second->bind(1);
            if (bindAO) {
                tex.ao_.second->bind(4);
            }
            tex.entityIds_.second->bind(2);
            cellCompacted->bindRange(
                BufferTarget::SHADER_STORAGE,
                kBufferIndex_PerAxisCellCompacted,
                static_cast<std::ptrdiff_t>(axis) * regionStride *
                    static_cast<int>(sizeof(std::uint32_t)),
                static_cast<size_t>(regionStride) * sizeof(std::uint32_t)
            );
            IRRender::device()->drawElementsInstancedIndirect(
                DrawMode::TRIANGLES,
                IndexType::UNSIGNED_SHORT,
                cellIndirectArgs,
                static_cast<std::ptrdiff_t>(axis) * kPerAxisCellIndirectStrideBytes
            );
        }

        // Overflow entries encode their own face and albedo at slot 25; the
        // resident axis textures supply only their dimensions, never AO.
        if (!overflowDrawDisabled_) {
            if (voxelEntityIdBuf_ == nullptr)
                voxelEntityIdBuf_ = IRRender::getNamedResource<Buffer>("VoxelEntityIdBuffer");
            axes.voxelEntityIds_.second->bindBase(
                BufferTarget::SHADER_STORAGE,
                kBufferIndex_VoxelEntityIds
            );
            frameData.frameData_.overflowMode_ = 1;
            frameData.updateFrameData(frameDataBuf_);
            Buffer *overflowScratch = axes.winnerIds_.second;
            overflowScratch->bindRange(
                BufferTarget::SHADER_STORAGE,
                kBufferIndex_PerAxisCellCompacted,
                static_cast<std::ptrdiff_t>(axes.entriesBaseUints_) * sizeof(std::uint32_t),
                static_cast<size_t>(axes.overflowCap_) * kFaceSortRecordWords *
                    sizeof(std::uint32_t)
            );
            IRRender::device()->drawElementsInstancedIndirect(
                DrawMode::TRIANGLES,
                IndexType::UNSIGNED_SHORT,
                axes.overflowDrawArgs_.second,
                0
            );
            voxelEntityIdBuf_->bindBase(BufferTarget::SHADER_STORAGE, kBufferIndex_VoxelEntityIds);
            frameData.frameData_.overflowMode_ = 0;
        }
    }

    void ensurePerAxisVisibilityBuffer(ivec2 framebufferSize) {
        const std::size_t pixels = static_cast<std::size_t>(framebufferSize.x) *
                                   static_cast<std::size_t>(framebufferSize.y);
        if (visibilityBuffer_ != nullptr && visibilityPixelCount_ == pixels) {
            return;
        }
        visibilityBuffer_ = std::make_unique<Buffer>(
            nullptr,
            (pixels + kVisibilityProbeWords) * sizeof(std::uint32_t),
            BUFFER_STORAGE_DYNAMIC
        );
        visibilityPixelCount_ = pixels;
    }

    // Compiled in `create()` on a pipeline whose fog pass is already
    // registered. A pipeline that registers FOG_TO_TRIXEL after this system
    // compiles them on its first fog-composing frame and stalls that frame.
    void createSurfaceFogPrograms() {
        const auto create = [](const char *name, const char *vertex, const char *fragment) {
            return IRRender::createNamedResource<ShaderProgram>(
                       name,
                       std::vector{
                           ShaderStage{vertex, ShaderType::VERTEX},
                           ShaderStage{fragment, ShaderType::FRAGMENT}
                       }
            ).second;
        };
        cardinalLightingFogProgram_ = create(
            "CanvasCardinalLightingFogProgram",
            IRRender::kFileVertTrixelToFramebuffer,
            IRRender::kFileFragTrixelToFramebufferLitVoxelsFog
        );
        scatterLightingFogProgram_ = create(
            "PerAxisSurfaceLightingFogProgram",
            IRRender::kFileVertPerAxisScatter,
            IRRender::kFileFragPerAxisSurfaceLightingFog
        );
        visibleLightingFogProgram_ = create(
            "PerAxisVisibleLightingFogProgram",
            IRRender::kFileVertPerAxisScatter,
            IRRender::kFileFragPerAxisVisibleLightingFog
        );
        if (queryStatsProgram_ != nullptr) {
            queryStatsFogProgram_ = create(
                "PerAxisQueryStatsFogProgram",
                IRRender::kFileVertPerAxisScatter,
                IRRender::kFileFragPerAxisQueryStatsFog
            );
        }
    }

    // The fog-composing twin of a lit scatter program; any other program is
    // never drawn while the composite fogs.
    ShaderProgram *surfaceFogTwin(ShaderProgram *program) const {
        if (program == queryStatsProgram_) {
            return queryStatsFogProgram_;
        }
        if (program == visibleLightingProgram_) {
            return visibleLightingFogProgram_;
        }
        return program == scatterLightingProgram_ ? scatterLightingFogProgram_ : program;
    }

    // Rebind slots 25/26 to VOXEL_TO_TRIXEL_STAGE_1's compaction buffers after the
    // cell compaction borrowed them. Looked up lazily by name (see the
    // voxel*Buf_ field comment); a no-op if the voxel system isn't registered.
    void restoreVoxelCompactionSlots() {
        IRPrefab::PerAxisCanvas::restoreVoxelCompactionSlots(voxelCompactedBuf_, voxelIndirectBuf_);
    }

    void executePresentedPickQuery(ivec2 cursorPixel, Buffer *destination) {
        auto &framebuffer = IREntity::getComponent<C_TrixelCanvasFramebuffer>("mainFramebuffer");
        auto &frameData = IREntity::getComponent<C_FrameDataTrixelToFramebuffer>("mainFramebuffer");
        const FrameDataTrixelToFramebuffer savedFrameData = frameData.frameData_;

        IRRender::resetBufferFromSeed(
            hoveredIdResetBuf_,
            destination,
            0,
            sizeof(HoveredEntityIdLayout)
        );
        destination->bindBase(BufferTarget::SHADER_STORAGE, kBufferIndex_HoveredEntityId);
        framebuffer.bindFramebuffer();
        IRRender::device()->setDepthTest(false);
        IRRender::device()->setDepthWrite(false);
        quadVao_->bind();

        for (const PresentedPickDraw &draw : presentedPickDraws_) {
            auto canvas = IREntity::getComponentOptional<C_TriangleCanvasTextures>(draw.canvas_);
            if (!canvas.has_value()) {
                continue;
            }
            frameData.frameData_ = draw.frameData_;
            frameData.frameData_.mouseFramebufferPixel_ = cursorPixel;
            frameData.frameData_.presentedPickSize_ = framebuffer.getResolutionPlusBuffer();
            frameData.frameData_.presentedPickEnabled_ = 1;
            frameData.frameData_.showHoverHighlight_ = 0.0f;
            frameData.updateFrameData(frameDataBuf_);

            if (draw.probe_) {
                bindShapeProbe(*canvas.value());
            } else if (draw.cardinalLighting_) {
                bindSunShadowResources();
            }
            draw.program_->use();
            if (draw.surfaceLighting_) {
                bindSurfaceLightingResources();
                surfaceAO_->getTexture()->bind(4);
            }
            canvas.value()->bind(0, 1, 2);
            if (draw.surfaceLighting_) {
                (cardinalGlitchOverrideEnabled_
                     ? canvas.value()->glitchPresentationOverrides_.second
                     : canvas.value()->getTextureColors())
                    ->bind(6);
            }
            IRRender::device()->setPolygonMode(PolygonMode::FILL);
            IRRender::device()->drawElements(
                DrawMode::TRIANGLES,
                IRShapes2D::kQuadIndicesLength,
                IndexType::UNSIGNED_SHORT
            );
            IRRender::device()->memoryBarrier(BarrierType::SHADER_STORAGE);
            if (draw.surfaceLighting_) {
                restoreSurfaceLightingResources();
            }
            if (draw.probe_) {
                restoreShapeProbe();
            }
        }

        if (presentedPickHasScatter_) {
            frameData.frameData_ = presentedPickScatterFrame_;
            auto axes =
                IREntity::getComponentOptional<C_PerAxisTrixelCanvases>(perAxisCanvasEntity_);
            if (axes.has_value() && axes.value()->isAllocated()) {
                frameData.frameData_.mouseFramebufferPixel_ = cursorPixel;
                frameData.frameData_.mouseFramebufferPixel_.y = compositeDepthTextureRow(
                    cursorPixel.y,
                    framebuffer.getResolutionPlusBuffer().y
                );
                scatterPickDepthProgram_->use();
                drawPerAxisFaces(frameData, *axes.value(), false);
                restoreVoxelCompactionSlots();
                resolveScatterHover(framebuffer, frameData, 2, cursorPixel);
            }
        }
        IRRender::device()->setDepthWrite(true);
        IRRender::device()->setDepthTest(true);
        hoveredIdBuf_->bindBase(BufferTarget::SHADER_STORAGE, kBufferIndex_HoveredEntityId);
        frameData.frameData_ = savedFrameData;
        frameData.updateFrameData(frameDataBuf_);
        program_->use();
    }

    void beginTick() {
        scatterHoverPending_ = false;
        presentedPickDraws_.clear();
        presentedPickHasScatter_ = false;
        {
            IR_PROFILE_SCOPE("ttf_hover_reset");
            IRRender::resetBufferFromSeed(
                hoveredIdResetBuf_,
                hoveredIdBuf_,
                0,
                sizeof(HoveredEntityIdLayout)
            );
        }

        guiCanvasOnScreen_ = IRPrefab::GuiCanvas::compositesOnScreen() ? IRRender::getCanvas("gui")
                                                                       : IREntity::kNullEntity;

        // The pose this frame's main composite draws with — the source a
        // rotation gesture starting next frame acquires the default pivot
        // from. Equivalent to reading it beside the tick's own yaw /
        // effective-camera reads: nothing in this system mutates the pose
        // between here and its per-canvas ticks, and stamping once per frame
        // here keeps the background / gui canvases from re-stamping it.
        IRRender::getRenderManager().stampDefaultPivotSourceFrame();

        // The one point per frame the continuous-zoom raster phase advances:
        // after the camera controls, ahead of every stage that places
        // camera-following content. Those stages read the sample this
        // publishes and never advance it themselves.
        const vec2 cameraIso = IRRender::getEffectiveCameraIso();
        const vec2 cameraZoom = IRRender::getCameraZoom();
        IRPrefab::Camera::prepareZoomFrame(cameraIso, cameraZoom);
        const IRMath::CameraRasterPhase *zoomFrame =
            IRPrefab::Camera::zoomFrame(cameraIso, cameraZoom);
        continuousPlacement_ = zoomFrame != nullptr;
        if (continuousPlacement_) {
            zoomFrame_ = *zoomFrame;
        }

        // Resolve the main canvas's per-axis trixel canvases once per frame for
        // the per-entity tick to consume without a getComponent on its own
        // iterating canvas. Re-resolved every frame; never held across
        // frames. Null unless the main canvas has the component AND it is
        // currently allocated (camera rotating) — VOXEL_TO_TRIXEL_STAGE_1's
        // beginTick already ran the per-frame allocate/release sync, so the
        // allocation state is current. At a cardinal these are released → the
        // tick takes the single-canvas gather path.
        perAxisCanvasEntity_ = IRRender::getCanvas("main");
        perAxisCanvases_ = nullptr;
        if (perAxisCanvasEntity_ != IREntity::kNullEntity) {
            auto perAxis =
                IREntity::getComponentOptional<C_PerAxisTrixelCanvases>(perAxisCanvasEntity_);
            if (perAxis.has_value() && (*perAxis.value()).isAllocated()) {
                perAxisCanvases_ = perAxis.value();
            }
        }

        const bool sunReceiverAvailable =
            findSystem(COMPUTE_SUN_SHADOW) != kNullSystemId &&
            perAxisCanvasEntity_ != IREntity::kNullEntity &&
            IREntity::getComponentOptional<C_CanvasSunShadow>(perAxisCanvasEntity_).has_value();
        const bool shapeReceiverAvailable =
            sunReceiverAvailable && findSystem(SHAPES_TO_TRIXEL) != kNullSystemId;
        scatterProbeEnabled_ =
            sunReceiverAvailable && IRRender::getDebugOverlay() == DebugOverlayMode::SURFACE_SHADOW;
        shapeProbeEnabled_ = shapeReceiverAvailable &&
                             IRRender::getDebugOverlay() == DebugOverlayMode::SURFACE_SHADOW;
        lighting_ = nullptr;
        trixelGlitch_ = nullptr;
        cardinalGlitchOverrideEnabled_ = false;
        surfaceAO_ = nullptr;
        surfaceLightVolume_ = nullptr;
        shapeLightingEnabled_ = false;
        const SystemId lightingId = findSystem(LIGHTING_TO_TRIXEL);
        if (lightingId != kNullSystemId) {
            lighting_ = getSystemParams<System<LIGHTING_TO_TRIXEL>>(lightingId);
        }
        // The producer owns eligibility and publishes only after preserving
        // this frame's albedo. Do not infer readiness from consumer resources.
        scatterLightingEnabled_ = lighting_ != nullptr && lighting_->perAxisSurfaceLightingReady_;
        cardinalLightingEnabled_ = lighting_ != nullptr && lighting_->cardinalSurfaceLightingReady_;
        const SystemId trixelGlitchId = findSystem(TRIXEL_GLITCH);
        if (trixelGlitchId != kNullSystemId) {
            trixelGlitch_ = getSystemParams<System<TRIXEL_GLITCH>>(trixelGlitchId);
        }
        cardinalGlitchOverrideEnabled_ = cardinalLightingEnabled_ && trixelGlitch_ != nullptr &&
                                         trixelGlitch_->cardinalPresentationOverrideReady_;
        if (scatterLightingEnabled_ || cardinalLightingEnabled_) {
            surfaceAO_ = lighting_->mainCanvasAO_;
            surfaceLightVolume_ = lighting_->mainCanvasLightVolume_;
        }
        surfaceFogEnabled_ = lighting_ != nullptr && lighting_->surfaceFogComposed();
        surfaceFog_ = surfaceFogEnabled_ ? lighting_->mainCanvasFog_ : nullptr;
        if (surfaceFogEnabled_) {
            if (cardinalLightingFogProgram_ == nullptr) {
                createSurfaceFogPrograms();
            }
            trixelToTrixelFrameBuf_ =
                IRRender::getNamedResourceOrNull<Buffer>("TrixelToTrixelFrameData");
        }
        logSurfaceRoute();
        // Fog still owns post-lighting colour on shape receivers: this route
        // has no fog-composing twin.
        if (shapeReceiverAvailable &&
            (IRRender::getDebugOverlay() == DebugOverlayMode::NONE ||
             IRRender::getDebugOverlay() == DebugOverlayMode::NORMALS ||
             (IRRender::isSpatialViewEnabled() &&
              IRRender::getDebugOverlay() == DebugOverlayMode::UNLIT)) &&
            findSystem(FOG_TO_TRIXEL) == kNullSystemId && lightingId != kNullSystemId &&
            !IRRender::getDepthColorDebugMode()) {
            auto ao = IREntity::getComponentOptional<C_CanvasAOTexture>(perAxisCanvasEntity_);
            auto volume = IREntity::getComponentOptional<C_CanvasLightVolume>(perAxisCanvasEntity_);
            auto behavior =
                IREntity::getComponentOptional<C_TrixelCanvasRenderBehavior>(perAxisCanvasEntity_);
            if (ao.has_value() && volume.has_value() && behavior.has_value() &&
                behavior.value()->useCameraPositionIso_) {
                surfaceAO_ = ao.value();
                surfaceLightVolume_ = volume.value();
                shapeLightingEnabled_ = true;
            }
        }
        if ((shapeProbeEnabled_ || shapeLightingEnabled_) && shapeProbeFrameBuf_ == nullptr) {
            shapeProbeFrameBuf_ = IRRender::getNamedResource<Buffer>("ShapeReceiverFrameData");
            shapeProbeFallbackBuf_ = IRRender::getNamedResource<Buffer>("ShapeReceiverFallback");
            shapeProducerFrameBuf_ = IRRender::getNamedResource<Buffer>("ShapesFrameDataBuffer");
            animationParamsBuf_ = IRRender::getNamedResource<Buffer>("AnimationParamsBuffer");
        }
        if ((scatterProbeEnabled_ || scatterLightingEnabled_ || shapeProbeEnabled_ ||
             shapeLightingEnabled_ || cardinalLightingEnabled_) &&
            sunFrameBuf_ == nullptr) {
            sunFrameBuf_ = IRRender::getNamedResource<Buffer>("ComputeSunShadowFrameData");
            sunDepthBuf_ = IRRender::getNamedResource<Buffer>("SunShadowDepthMap");
        }
        program_->use();
        quadVao_->bind();
        auto &framebuffer = IREntity::getComponent<C_TrixelCanvasFramebuffer>("mainFramebuffer");
        if (visibilityPrepassEnabled_ && scatterLightingEnabled_) {
            ensurePerAxisVisibilityBuffer(framebuffer.getResolutionPlusBuffer());
        }
        framebuffer.bindFramebuffer();
        framebuffer.clear();
    }

    static SystemId create() {
        IRPrefab::GuiCanvas::ensureDisplaySingleton();
        IRRender::createNamedResource<ShaderProgram>(
            "CanvasCardinalLightingProgram",
            std::vector{
                ShaderStage{IRRender::kFileVertTrixelToFramebuffer, ShaderType::VERTEX},
                ShaderStage{IRRender::kFileFragTrixelToFramebufferLitVoxels, ShaderType::FRAGMENT}
            }
        );
        IRRender::createNamedResource<ShaderProgram>(
            "CanvasShapeLightingProgram",
            std::vector{
                ShaderStage{IRRender::kFileVertTrixelToFramebuffer, ShaderType::VERTEX},
                ShaderStage{IRRender::kFileFragTrixelToFramebufferLitShapes, ShaderType::FRAGMENT}
            }
        );
        IRRender::createNamedResource<ShaderProgram>(
            "CanvasToFramebufferProgram",
            std::vector{
                ShaderStage{IRRender::kFileVertTrixelToFramebuffer, ShaderType::VERTEX},
                ShaderStage{IRRender::kFileFragTrixelToFramebuffer, ShaderType::FRAGMENT}
            }
        );
        IRRender::createNamedResource<ShaderProgram>(
            "CanvasSurfaceShadowProbeProgram",
            std::vector{
                ShaderStage{IRRender::kFileVertTrixelToFramebuffer, ShaderType::VERTEX},
                ShaderStage{IRRender::kFileFragTrixelToFramebufferShapes, ShaderType::FRAGMENT}
            }
        );
        // Smooth camera Z-yaw forward-scatter composite — see
        // drawPerAxisScatter. Instanced over the per-axis canvas grid.
        IRRender::createNamedResource<ShaderProgram>(
            "PerAxisScatterProgram",
            std::vector{
                ShaderStage{IRRender::kFileVertPerAxisScatter, ShaderType::VERTEX},
                ShaderStage{IRRender::kFileFragPerAxisScatter, ShaderType::FRAGMENT}
            }
        );
        IRRender::createNamedResource<ShaderProgram>(
            "PerAxisPickDepthProgram",
            std::vector{
                ShaderStage{IRRender::kFileVertPerAxisScatter, ShaderType::VERTEX},
                ShaderStage{IRRender::kFileFragPerAxisPickDepth, ShaderType::FRAGMENT}
            }
        );
        IRRender::createNamedResource<ShaderProgram>(
            "PerAxisSurfaceShadowProbeProgram",
            std::vector{
                ShaderStage{IRRender::kFileVertPerAxisScatter, ShaderType::VERTEX},
                ShaderStage{IRRender::kFileFragPerAxisSurfaceShadow, ShaderType::FRAGMENT}
            }
        );
        IRRender::createNamedResource<ShaderProgram>(
            "PerAxisSurfaceLightingProgram",
            std::vector{
                ShaderStage{IRRender::kFileVertPerAxisScatter, ShaderType::VERTEX},
                ShaderStage{IRRender::kFileFragPerAxisSurfaceLighting, ShaderType::FRAGMENT}
            }
        );
        IRRender::createNamedResource<ShaderProgram>(
            "PerAxisVisibleLightingProgram",
            std::vector{
                ShaderStage{IRRender::kFileVertPerAxisScatter, ShaderType::VERTEX},
                ShaderStage{IRRender::kFileFragPerAxisVisibleLighting, ShaderType::FRAGMENT}
            }
        );
        IRRender::createNamedResource<Buffer>(
            "TrixelToFramebufferFrameData",
            nullptr,
            sizeof(FrameDataTrixelToFramebuffer),
            BUFFER_STORAGE_DYNAMIC,
            BufferTarget::UNIFORM,
            kBufferIndex_FrameDataUniformIsoTriangles
        );
        HoveredEntityIdLayout initData;
        IRRender::createNamedResource<Buffer>(
            "HoveredEntityIdBuffer",
            &initData,
            sizeof(initData),
            BUFFER_STORAGE_DYNAMIC | BUFFER_STORAGE_MAP_READ | BUFFER_STORAGE_MAP_PERSISTENT |
                BUFFER_STORAGE_MAP_COHERENT,
            BufferTarget::SHADER_STORAGE,
            kBufferIndex_HoveredEntityId
        );
        IRRender::createNamedResource<Buffer>(
            "HoveredEntityIdReset",
            &initData,
            sizeof(initData),
            BUFFER_STORAGE_NONE
        );

        // Exclude detached per-entity canvases: those are composited at the
        // owning entity's iso position by ENTITY_CANVAS_TO_FRAMEBUFFER. Without
        // the exclude this full-screen pass would also blit each detached
        // canvas across the whole framebuffer (a second camera-scaled copy).
        SystemId id = registerSystem<
            TRIXEL_TO_FRAMEBUFFER,
            C_TriangleCanvasTextures,
            C_Name,
            Exclude<C_DetachedCanvas>>("CanvasToFramebuffer");
        auto *sys = getSystemParams<System<TRIXEL_TO_FRAMEBUFFER>>(id);
        sys->frameDataBuf_ = IRRender::getNamedResource<Buffer>("TrixelToFramebufferFrameData");
        sys->hoveredIdBuf_ = IRRender::getNamedResource<Buffer>("HoveredEntityIdBuffer");
        sys->hoveredIdResetBuf_ = IRRender::getNamedResource<Buffer>("HoveredEntityIdReset");
        sys->program_ = IRRender::getNamedResource<ShaderProgram>("CanvasToFramebufferProgram");
        sys->cardinalLightingProgram_ =
            IRRender::getNamedResource<ShaderProgram>("CanvasCardinalLightingProgram");
        sys->shapeLightingProgram_ =
            IRRender::getNamedResource<ShaderProgram>("CanvasShapeLightingProgram");
        sys->shapeProbeProgram_ =
            IRRender::getNamedResource<ShaderProgram>("CanvasSurfaceShadowProbeProgram");
        sys->scatterProgram_ = IRRender::getNamedResource<ShaderProgram>("PerAxisScatterProgram");
        sys->scatterPickDepthProgram_ =
            IRRender::getNamedResource<ShaderProgram>("PerAxisPickDepthProgram");
        sys->scatterProbeProgram_ =
            IRRender::getNamedResource<ShaderProgram>("PerAxisSurfaceShadowProbeProgram");
        sys->scatterLightingProgram_ =
            IRRender::getNamedResource<ShaderProgram>("PerAxisSurfaceLightingProgram");
        sys->visibleLightingProgram_ =
            IRRender::getNamedResource<ShaderProgram>("PerAxisVisibleLightingProgram");
        IRRender::getRenderManager().setMouseTrixelPickQuery(
            [sys](ivec2 cursorPixel, Buffer *destination) {
                sys->executePresentedPickQuery(cursorPixel, destination);
            }
        );
        const char *visibilityPrepass = std::getenv("IR_PERAXIS_VISIBILITY_PREPASS");
        sys->visibilityPrepassEnabled_ = visibilityPrepass != nullptr &&
                                         visibilityPrepass[0] == '1' &&
                                         visibilityPrepass[1] == '\0';
        const char *visibilityStats = std::getenv("IR_PERAXIS_VISIBILITY_STATS");
        sys->visibilityStatsEnabled_ =
            visibilityStats != nullptr && visibilityStats[0] == '1' && visibilityStats[1] == '\0';
        if (sys->visibilityPrepassEnabled_ && sys->visibilityStatsEnabled_) {
            IRRender::createNamedResource<ShaderProgram>(
                "PerAxisQueryStatsProgram",
                std::vector{
                    ShaderStage{IRRender::kFileVertPerAxisScatter, ShaderType::VERTEX},
                    ShaderStage{IRRender::kFileFragPerAxisQueryStats, ShaderType::FRAGMENT}
                }
            );
            sys->queryStatsProgram_ =
                IRRender::getNamedResource<ShaderProgram>("PerAxisQueryStatsProgram");
        }
        sys->quadVao_ = IRRender::getNamedResource<VAO>("QuadVAO");
        // The render ordering contract registers FOG_TO_TRIXEL ahead of this
        // system, so a fog pipeline compiles its fog-composing programs here,
        // before the first frame.
        if (findSystem(FOG_TO_TRIXEL) != kNullSystemId) {
            sys->createSurfaceFogPrograms();
        }
        sys->overflowDrawDisabled_ = std::getenv("IR_PERAXIS_OVERFLOW_DISABLE") != nullptr;
        const char *overflowCensus = std::getenv("IR_PERAXIS_OVERFLOW_CENSUS");
        sys->overflowCensusEnabled_ =
            overflowCensus != nullptr && overflowCensus[0] == '1' && overflowCensus[1] == '\0';
        if (sys->overflowCensusEnabled_) {
            sys->overflowCensusProgram_ =
                IRRender::createNamedResource<ShaderProgram>(
                    "PerAxisOverflowCensusProgram",
                    std::vector{
                        ShaderStage{IRRender::kFileCompPerAxisOverflowCensus, ShaderType::COMPUTE}
                    }
                ).second;
            sys->overflowCensusBuffer_ = std::make_unique<Buffer>(
                nullptr,
                kOverflowCensusCounters * sizeof(std::uint32_t),
                BUFFER_STORAGE_DYNAMIC
            );
        }
        sys->gatherFilterDiagnostic_ = IRPrefab::GatherFilter::diagnosticFromEnvironment();
        // NOT observer-tagged: the tick owns GpuSubStageScopes, which
        // reuse the observer's timestamp attachment slot.
        return id;
    }

    // Game-pixel half of the snapped-zoom anti-vibration decomposition (see
    // `IRMath::cameraSubPixelOffsets`). `FRAMEBUFFER_TO_SCREEN` consumes the
    // matching `screenPxResidual_` from the same helper to keep the two stages
    // byte-for-byte consistent at game-pixel boundaries. Valid only while one
    // backing texel spans whole framebuffer pixels; the continuous zoom policy
    // places with `IRMath::cameraRasterGatherTranslation` instead.
    static vec2 snappedGatherTranslation(const vec2 &cameraTrixelOffset, const vec2 &zoomLevel) {
        const IRMath::CameraSubPixelOffsets sub =
            IRMath::cameraSubPixelOffsets(cameraTrixelOffset, zoomLevel, ivec2(1));
        return vec2(sub.framebufferGamePxOffset_);
    }

    // IRPrefab::PerAxisCanvas::scatterCameraOffset, under the name this
    // system's callers use.
    static vec2 perAxisScatterCameraOffset(
        const IRMath::CameraRasterPhase *zoomFrame,
        const vec2 &cameraIso,
        const vec2 &framebufferPxPerCell
    ) {
        return IRPrefab::PerAxisCanvas::scatterCameraOffset(
            zoomFrame,
            cameraIso,
            framebufferPxPerCell
        );
    }

    // Framebuffer translation of one canvas's gather quad. @p zoomFrame is the
    // frame's continuous-zoom sample, or null under the snapped policy.
    // @p canvasCameraIso is the camera offset the canvas follows (zero when it
    // ignores the camera), @p canvasZoomLevel its display zoom over
    // @p canvasDensity.
    //
    // Only a canvas that follows BOTH the camera's position and its zoom is
    // placed by the camera. Any other canvas (the GUI canvas, a fixed-zoom
    // overlay) keeps the snapped translation at every policy: the continuous
    // term would shift it by the carried phase each time the zoom moved.
    static vec2 canvasGatherTranslation(
        const IRMath::CameraRasterPhase *zoomFrame,
        const C_TrixelCanvasRenderBehavior &behavior,
        const vec2 &canvasCameraIso,
        const vec2 &canvasZoomLevel,
        int canvasDensity
    ) {
        const vec2 parityOffsetIso = vec2(behavior.parityOffsetIsoX_, behavior.parityOffsetIsoY_);
        if (zoomFrame != nullptr && behavior.useCameraPositionIso_ && behavior.useCameraZoom_) {
            const vec2 displayTranslation(
                IRMath::cameraRasterGatherTranslation(
                    *zoomFrame,
                    canvasCameraIso * static_cast<float>(canvasDensity),
                    parityOffsetIso,
                    canvasDensity
                )
            );
            // Canvas texel Y decreases as the fragment's framebuffer Y increases.
            // The final screen residual uses the output backend's separate convention.
            return displayTranslation * vec2(1.0f, -IRPlatform::kIsoToScreenSign.y);
        }
        return snappedGatherTranslation(
            (canvasCameraIso + parityOffsetIso) * vec2(canvasDensity),
            canvasZoomLevel
        );
    }
};

} // namespace IRSystem

#endif /* SYSTEM_TRIXEL_TO_FRAMEBUFFER_H */
