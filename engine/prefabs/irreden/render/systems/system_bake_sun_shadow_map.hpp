#ifndef SYSTEM_BAKE_SUN_SHADOW_MAP_H
#define SYSTEM_BAKE_SUN_SHADOW_MAP_H

// Bakes a sun-aligned 2D depth buffer from the iso canvas distance
// texture so COMPUTE_SUN_SHADOW resolves shadows with a single texel
// read per pixel.
//
// Pipeline: must run after the geometry stages (trixelDistances must be
// populated) and before COMPUTE_SUN_SHADOW (which reads the baked buffer).
// Owns the full FrameDataSun UBO upload — sun direction, basis, AABB,
// flags — so downstream consumers (COMPUTE_SUN_SHADOW, COMPUTE_VOXEL_AO,
// LIGHTING_TO_TRIXEL) read coherent state every frame.
//
// Slot 28 is shared with the occupancy grid (read by AO + light-volume).
// Both producers rebind the slot before their own dispatch, so the alias
// is safe.

#include <irreden/ir_render.hpp>
#include <irreden/render/shader.hpp>
#include <irreden/render/shader_names.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_profile.hpp>
#include <irreden/profile/scope_timer.hpp>

#include <irreden/render/components/component_light_source.hpp>
#include <irreden/render/components/component_triangle_canvas_textures.hpp>
#include <irreden/render/components/component_canvas_sun_shadow.hpp>
#include <irreden/render/components/component_canvas_fog_of_war.hpp>
#include <irreden/render/components/component_trixel_canvas_render_behavior.hpp>
#include <irreden/render/components/component_per_axis_trixel_canvases.hpp>
#include <irreden/render/camera.hpp>
#include <irreden/render/cull_viewport_state.hpp>
#include <irreden/render/canvas_coverage.hpp>
#include <irreden/render/gpu_stage_timing.hpp>
#include <irreden/render/gpu_stage_timing_observer.hpp>
#include <irreden/render/fog_of_war.hpp>
#include <irreden/render/per_axis_canvas.hpp>
#include <irreden/render/sun_shadow_constants.hpp>
#include <irreden/render/sun_exact_stand_down.hpp>
#include <irreden/render/sun_face_query_layout.hpp>
#include <irreden/render/sun_record_demand.hpp>

// World sun-shadow cast for opt-in world-placed detached re-voxelize solids.
// The resolve-then-bake driver reuses the main-frame restore
// helpers and gathers the opt-in detached canvases off C_EntityCanvas (the
// same component the composite iterates).
#include <irreden/render/components/component_entity_canvas.hpp>
#include <irreden/render/voxel_frame_data.hpp>
#include <irreden/render/voxel_dispatch_grid.hpp>

#include <array>
#include <chrono>
#include <string>
#include <utility>

#include <cstddef>
#include <cstdint>
#include <vector>

using namespace IRComponents;
using namespace IRMath;
using namespace IRRender;

namespace IRSystem {

using IRPrefab::SunShadow::kCascadeSplitRatio;
using IRPrefab::SunShadow::kSunShadowCascadeCount;
using IRPrefab::SunShadow::kSunShadowMapDim;
using IRPrefab::SunShadow::kSunShadowMaxDistance;
constexpr int kBakeSunShadowGroupSize = 16;
// Pixel tile of c_bake_sun_shadow_map_cooperative, whose splat boxes one
// threadgroup window of kSunDepthSlabWindowTexels reduces; IR_SUN_BAKE_GROUP_SIZE
// in that wrapper and the Metal threadgroup registry carry the same value.
constexpr int kBakeSunShadowCooperativeGroupSize = 8;
// coverage-splat radius (sun texels): c_bake_sun_shadow_map atomicMin's
// each caster's depth into a (2·r+1)² box, filling the sun texels a grazing /
// point-scattered caster footprint leaves empty (the moth-eaten cast-shadow
// holes). Engaged for the legacy cardinal main-canvas bake and the world-placed
// cast resolve (its cast has the same defect). The finite-coverage analytic-
// caster bake and PER-AXIS resolve zero it via patchSunSplatRadius. Doubles as
// the shader kill switch — 0 forces the exact single-write path. r is the
// measured minimum on a decontaminated genuine cast, and 7 is also the nibble
// cap the displacement encoding can carry. A larger radius requires widening
// that encoding. Radius sweeps and the atomic
// cost rule: docs/design/sun-shadow-bake-coverage.md.
//
// Changing this radius is NOT output-neutral for world-placed detached
// solids: the world-placed cast resolve keeps the splat engaged, so
// their cast EDGES move with r. Only the per-axis resolve is radius-0 and
// therefore radius-invariant — the canvas_stress so3_* / revoxelize_* shots
// contain world-placed content and WILL diff on any radius change. Re-bless
// those references deliberately, never reflexively.
constexpr int kSunSplatMaxTexels = 7;
static_assert(kSunSplatMaxTexels < 8, "Splat offsets must reserve -8 for finite surface writes");
static_assert(
    float(IRPrefab::SunShadow::kSunDepthSlabWidthUnits) == kSunShadowMaxDistance,
    "Depth-slab extrema answer a throw-wide window only when the slab is one throw wide"
);

// World-placed re-voxelize caster gathered by gatherWorldPlacedCasters()
// below. Hoisted to namespace scope (mirrors LightGatherRecord
// in system_compute_light_volume.hpp) so a read-back consumer — the culling
// minimap's caster domain can name the type without reaching
// into System<BAKE_SUN_SHADOW_MAP>'s private members.
struct WorldPlacedCaster {
    const C_TriangleCanvasTextures *textures_ = nullptr;
    vec3 worldCellOffset_{0.0f};
    bool fogBody_ = true;
};

struct DetachedShadowFrame {
    vec4 worldOriginAndDensity_;
    vec4 viewToWorld_;
    ivec4 fogPolicy_;
};
static_assert(sizeof(DetachedShadowFrame) == 48, "DetachedShadowFrame must match the shader UBO");
static_assert(
    offsetof(DetachedShadowFrame, viewToWorld_) == 16, "Quaternion must begin at byte 16"
);

// Frame of one voxel-face cast: the cells a canvas rasterizes are the cells it
// casts. A revoxelized canvas casts its resampled lattice, the geometry its
// receiver reads and its display shows; an authored-grid caster cuts through
// that lattice and marks whole half-faces of the displayed staircase as
// self-shadowed (docs/design/revoxelized-display-fidelity.md, "Direct sun").
struct VoxelSunFaceFrame {
    vec4 worldOrigin_; // xyz: world translation; w: per-axis raster enabled
    vec4 viewToWorld_;
    ivec4 dispatch_;
    ivec4 admission_; // x: count / scan / bake; y: workgroup count
};
static_assert(sizeof(VoxelSunFaceFrame) == 64, "Voxel sun-face frame must match the shader UBO");

// The count, scan and emit frames of one voxel-face cast, bound per pass with
// bindRange. The 256-byte stride meets the largest uniform offset alignment GL
// permits, so no device query is needed.
struct VoxelSunFacePassFrames {
    static constexpr std::size_t kStride = 256;
    struct Slot {
        VoxelSunFaceFrame frame_;
        std::array<std::uint8_t, kStride - sizeof(VoxelSunFaceFrame)> padding_{};
    };
    std::array<Slot, 3> slots_{};
};
static_assert(sizeof(VoxelSunFacePassFrames::Slot) == VoxelSunFacePassFrames::kStride);

template <> struct System<BAKE_SUN_SHADOW_MAP> {
    ShaderProgram *hierarchyProgram_ = nullptr;
    // Indexed [ordered][pass]: the unordered build supplies the root extent the
    // leaf-order cells divide; only the ordered build is queryable.
    std::array<std::array<Buffer *, IRPrefab::SunShadow::kSourceFaceHierarchyMaxBuildPasses>, 2>
        hierarchyFrames_{};
    // Count, scan and scatter passes of the leaf order, in dispatch order.
    std::array<Buffer *, 3> hierarchyOrderFrames_{};

    // Record pool sizing. recordGrownCapacity_ starts at the default layout and
    // grows between frames to the smallest power of two holding a completed
    // demand sample, never past recordCapacityCeiling_ and never back down. A
    // frame whose demand first exceeds the pool loses records; the next frame
    // after the sample completes runs at the grown capacity. recordLayout_ is
    // the live pool: the grown capacity, or no records while the exact searches
    // stand down.
    IRPrefab::SunShadow::SourceFaceLayout recordLayout_{};
    std::uint32_t recordGrownCapacity_ = IRPrefab::SunShadow::kSourceFaceCapacity;
    IRPrefab::SunShadow::ExactStandDown exactStandDown_{};
    std::uint32_t recordCapacityCeiling_ = IRPrefab::SunShadow::kSourceFaceCapacityCeiling;
    IRPrefab::SunShadow::SourceFaceDemandRing recordDemandRing_{};
    std::uint64_t recordDemandSampledFrame_ = 0;
    std::uint32_t recordDemandPeak_ = 0;
    std::uint64_t recordExhaustedSamples_ = 0;
    std::uint32_t recordCapacityChanges_ = 0;
    bool recordCeilingWarned_ = false;
    bool voxelFaceCoverage_ = true;
    // Diagnostic for the raster-only route: the second-depth bake program keeps
    // each texel's second distinct depth in the otherwise empty indexed
    // fallback layer and the receiver tests it as an independent layer. A
    // compile-time variant, so the production bake carries no switch. Two
    // distinct distant depths still hide a lower caster
    // (docs/design/sun-face-index-capacity.md).
    bool retainSecondPrimaryDepth_ = false;
    ShaderProgram *bakeSecondDepthProgram_ = nullptr;
    // The depth-slab layer's splat writer: constructed only when the layer is
    // compiled in, and dispatched only where the coverage splat is engaged, since
    // one write per pixel has no redundancy for the window to remove. Which
    // kernel writes never changes the layer's state, only its cost.
    ShaderProgram *bakeCooperativeProgram_ = nullptr;

    struct RasterBakeDispatch {
        ShaderProgram *program_;
        int groupSize_;
    };
    RasterBakeDispatch rasterBakeDispatch(bool splatEngaged) const {
        if (!IRPrefab::SunShadow::kSunDepthSlabDirectMapped && bakeCooperativeProgram_ != nullptr &&
            splatEngaged && !retainSecondPrimaryDepth_) {
            return {bakeCooperativeProgram_, kBakeSunShadowCooperativeGroupSize};
        }
        return {
            retainSecondPrimaryDepth_ ? bakeSecondDepthProgram_ : bakeProgram_,
            kBakeSunShadowGroupSize
        };
    }
    bool coverageFrameOpen_ = false;
    bool frameUsesFiniteCoverage_ = false;
    // Resolved once per frame when the coverage frame opens; valid until endTick.
    C_CullViewport *cullViewport_ = nullptr;
    Buffer *analyticCasterFrameBuf_ = nullptr;
    std::pair<ResourceId, Texture2D *> analyticCasterDepth_{0, nullptr};
    ivec2 analyticCasterSize_{0};
    bool analyticCasterReady_ = false;
    FrameDataVoxelToCanvas analyticCasterFrame_{};

    // subData can orphan the Metal buffer, so every radius patch rebinds it.
    // The guard keeps the resident frame canonical across temporary no-splat dispatches.
    void patchSunSplatRadius(float radiusTexels) {
        sunShadowFrameDataBuf_
            ->subData(offsetof(FrameDataSun, sunSplatMaxTexels_), sizeof(float), &radiusTexels);
        sunShadowFrameDataBuf_->bindBase(BufferTarget::UNIFORM, kBufferIndex_FrameDataSun);
    }

    struct SunSplatRestoreGuard {
        System<BAKE_SUN_SHADOW_MAP> &sys_;
        float radiusTexels_;
        bool active_ = true;
        ~SunSplatRestoreGuard() {
            if (active_) {
                sys_.patchSunSplatRadius(radiusTexels_);
            }
        }
    };

    // Resolve and analytic-caster depth textures have no entity-id plane, so
    // their bake dispatch cannot distinguish BODY from FIELD. World-placed and
    // analytic-shape FIELD samples are cut by their feeder; the legacy
    // per-axis route deliberately remains uncut until its raster publishes
    // the retained caster set.
    void patchFogCasterPrecut(int precut) {
        sunShadowFrameDataBuf_->subData(
            offsetof(FrameDataSun, fogCeilingEnabled_) + sizeof(int),
            sizeof(int),
            &precut
        );
        sunShadowFrameDataBuf_->bindBase(BufferTarget::UNIFORM, kBufferIndex_FrameDataSun);
    }

    struct FogCasterPrecutRestoreGuard {
        System<BAKE_SUN_SHADOW_MAP> &sys_;
        ~FogCasterPrecutRestoreGuard() {
            sys_.patchFogCasterPrecut(0);
        }
    };

    Texture2D *prepareAnalyticCasterDepth(const GPUShapesFrameData &shapeFrame) {
        const ivec2 size = shapeFrame.canvasSize;
        if (!frameUsesFiniteCoverage_ || frameData_.shadowsEnabled_ == 0) {
            return nullptr;
        }
        if (analyticCasterDepth_.second == nullptr || analyticCasterSize_.x < size.x ||
            analyticCasterSize_.y < size.y) {
            if (analyticCasterDepth_.second != nullptr) {
                IRRender::destroyResource<Texture2D>(analyticCasterDepth_.first);
            }
            analyticCasterSize_ = IRMath::max(analyticCasterSize_, size);
            analyticCasterDepth_ =
                IRComponents::detail::makeCanvasDistanceTexture(analyticCasterSize_);
        }
        const int empty = IRConstants::kTrixelDistanceMaxDistance;
        analyticCasterDepth_.second
            ->clear(PixelDataFormat::RED_INTEGER, PixelDataType::INT32, &empty);
        analyticCasterFrame_.cameraTrixelOffset_ = shapeFrame.cameraTrixelOffset;
        analyticCasterFrame_.trixelCanvasOffsetZ1_ = shapeFrame.trixelCanvasOffsetZ1;
        analyticCasterFrame_.canvasSizePixels_ = shapeFrame.canvasSize;
        analyticCasterFrame_.voxelRenderOptions_ = shapeFrame.voxelRenderOptions;
        analyticCasterFrame_.cameraViewRotation_ = shapeFrame.cameraViewRotation;
        analyticCasterFrame_.visualYaw_ = shapeFrame.visualYaw;
        analyticCasterFrame_.rasterYaw_ = shapeFrame.rasterYaw;
        analyticCasterFrame_.residualYaw_ =
            shapeFrame.smoothYawEnabled ? shapeFrame.residualYaw : 0.0f;
        bindFogObservers();
        analyticCasterReady_ = true;
        return analyticCasterDepth_.second;
    }

    // Runs pre-cut; `canvasEntityIds` only fills the image unit the kernel
    // declares.
    void bakeAnalyticCasterDepth(const Texture2D *canvasEntityIds) {
        if (!analyticCasterReady_)
            return;
        analyticCasterFrameBuf_->subData(0, sizeof(analyticCasterFrame_), &analyticCasterFrame_);
        analyticCasterFrameBuf_->bindBase(
            BufferTarget::UNIFORM,
            kBufferIndex_FrameDataVoxelToCanvas
        );
        sunShadowDepthMap_->bindBase(BufferTarget::SHADER_STORAGE, kBufferIndex_SunShadowDepthMap);
        bindFogObservers();
        bakeProgram_->use();
        analyticCasterDepth_.second->bindAsImage(0, TextureAccess::READ_ONLY, TextureFormat::R32I);
        canvasEntityIds->bindAsImage(3, TextureAccess::READ_ONLY, TextureFormat::RG32UI);
        patchFogCasterPrecut(1);
        const FogCasterPrecutRestoreGuard fogPrecutGuard{*this};
        const bool cardinalFrame = analyticCasterFrame_.residualYaw_ == 0.0f &&
                                   IRMath::dot(
                                       analyticCasterFrame_.cameraViewRotation_,
                                       analyticCasterFrame_.cameraViewRotation_
                                   ) < 0.5f;
        if (cardinalFrame) {
            patchSunSplatRadius(0.0f);
        }
        const SunSplatRestoreGuard splatGuard{*this, frameData_.sunSplatMaxTexels_, cardinalFrame};
        IRRender::device()->dispatchCompute(
            IRMath::divCeil(analyticCasterFrame_.canvasSizePixels_.x, kBakeSunShadowGroupSize),
            IRMath::divCeil(analyticCasterFrame_.canvasSizePixels_.y, kBakeSunShadowGroupSize),
            1
        );
        IRRender::device()->memoryBarrier(BarrierType::SHADER_STORAGE);
        voxelFrameDataBuf_->bindBase(BufferTarget::UNIFORM, kBufferIndex_FrameDataVoxelToCanvas);
        analyticCasterReady_ = false;
    }

    ShaderProgram *boxSunProgram_ = nullptr;

    void bakeAnalyticBoxes(int count, int subdivisions) {
        if (!frameUsesFiniteCoverage_ || frameData_.shadowsEnabled_ == 0 || count == 0)
            return;
        const ivec2 grid = voxelDispatchGridForCount(count);
        constexpr int kTargetBoxCastWorkgroups = 256;
        constexpr int kMaxBoxCastWorkgroupsPerShape = 32;
        const int workgroupsPerShape =
            IRMath::clamp(kTargetBoxCastWorkgroups / count, 1, kMaxBoxCastWorkgroupsPerShape);
        const ivec4 params(count, grid.x, subdivisions, workgroupsPerShape);
        voxelFaceFrameBuf_->subData(0, sizeof(params), &params);
        voxelFaceFrameBuf_->bindBase(BufferTarget::UNIFORM, kBufferIndex_RevoxelizeDetachedParams);
        sunShadowFrameDataBuf_->bindBase(BufferTarget::UNIFORM, kBufferIndex_FrameDataSun);
        sunShadowDepthMap_->bindBase(BufferTarget::SHADER_STORAGE, kBufferIndex_SunShadowDepthMap);
        bindFogObservers();
        boxSunProgram_->use();
        IRRender::device()->dispatchCompute(grid.x, grid.y, workgroupsPerShape);
        IRRender::device()->memoryBarrier(BarrierType::SHADER_STORAGE);
        revoxelizeParamsBuf_->bindBase(
            BufferTarget::UNIFORM,
            kBufferIndex_RevoxelizeDetachedParams
        );
    }

    ShaderProgram *voxelFaceProgram_ = nullptr;
    Buffer *voxelFaceFrameBuf_ = nullptr;
    // One buffer per voxel-face cast in a frame, indexed by the cast's ordinal.
    // Its single whole-buffer write lands before its first encode that frame,
    // so Metal writes it in place instead of replacing the backing per pass.
    std::vector<Buffer *> voxelFacePassFrames_;
    std::size_t voxelFacePassFrameCursor_ = 0;
    Buffer *voxelFaceAdmissionScratch_ = nullptr;
    Buffer *voxelIndirectBuf_ = nullptr;
    std::size_t voxelFaceAdmissionGroups_ = 0;
    ShaderProgram *clearProgram_ = nullptr;
    ShaderProgram *bakeProgram_ = nullptr;
    Buffer *sunShadowDepthMap_ = nullptr;
    Buffer *sunShadowFrameDataBuf_ = nullptr;
    Buffer *voxelFrameDataBuf_ = nullptr;
    Buffer *detachedShadowFrameBuf_ = nullptr;
    Buffer *fogObserverBuf_ = nullptr;
    Buffer *revoxelizeParamsBuf_ = nullptr;
    FrameDataSun frameData_{};
    FrameDataFogObservers fogObservers_{};
    Texture2D *fogWindow_ = nullptr;
    Texture2D *fogWindowPlaceholder_ = nullptr;

    void bindFogObservers() {
        fogObserverBuf_->bindBase(BufferTarget::UNIFORM, kBufferIndex_FogObservers);
        fogWindow_->bindAsImage(4, TextureAccess::READ_ONLY, TextureFormat::RG32UI);
    }

    void refreshFogCeilingFrame() {
        fogObservers_ = FrameDataFogObservers{};
        fogWindow_ = fogWindowPlaceholder_;
        const IREntity::EntityId mainCanvas = IRRender::getCanvas("main");
        const auto fog = IREntity::getComponentOptional<C_CanvasFogOfWar>(mainCanvas);
        if (fog.has_value()) {
            fogObservers_ = fog.value()->observers_;
            fogWindow_ = fog.value()->getTexture();
        }
        const vec2 horizontalSun = vec2(IRRender::getSunDirection());
        // A vertical sun cannot project caster height beyond its own XY
        // footprint, so cutting it reveals no hidden height. Preserve the
        // established self-shadow result for that byte-identity regime.
        const bool projectsHeight = IRMath::dot(horizontalSun, horizontalSun) > 0.0f;
        frameData_.fogCeilingEnabled_.x =
            IRPrefab::Fog::anyCeilingEnabled(fogObservers_) && projectsHeight ? 1 : 0;
        if (frameData_.fogCeilingEnabled_.x == 0) {
            // The shape caster has no FrameDataSun binding. An empty uploaded
            // source set is its equivalent identity fast path.
            fogObservers_.visionCircleCount_ = 0;
        }
        fogObserverBuf_->subData(0, sizeof(fogObservers_), &fogObservers_);
    }

    // Smooth camera Z-yaw state, re-resolved every frame.
    IREntity::EntityId perAxisCanvasEntity_ = IREntity::kNullEntity;
    C_PerAxisTrixelCanvases *perAxisCanvases_ = nullptr;

    // World sun-shadow cast uses resolve-then-bake.
    // Opt-in world-placed detached re-voxelize solids gathered once per frame in
    // beginTick (off C_EntityCanvas, the same component the composite iterates).
    // The cast mirrors the per-axis resolve precedent above faithfully: scatter
    // every caster's model-frame distances (+ its world cell origin) into ONE
    // shared main-canvas-layout scratch, blit to the resolve texture, then ONE
    // extra bake dispatch through the cardinal recovery. The bake
    // only ever reads main-canvas-layout depth sources — a foreign model-frame
    // canvas texture is never a bake input because a direct read returns empty
    // through Metal's image-atomic scratch indirection. An empty caster list
    // leaves the main-canvas bake unchanged.
    // (`WorldPlacedCaster` itself lives at namespace scope above.)
    std::vector<WorldPlacedCaster> worldPlacedCasters_;
    FrameDataVoxelToCanvas voxelFrameScratch_{};
    const C_TriangleCanvasTextures *mainTextures_ = nullptr;
    const C_VoxelPool *mainPool_ = nullptr;
    const C_CanvasLocalRotation *mainRotation_ = nullptr;

    ShaderProgram *worldPlacedScatterProgram_ = nullptr;
    ShaderProgram *worldPlacedBlitProgram_ = nullptr;
    // Main-canvas-sized front-most iso-depth scratch + the resolve texture the
    // extra bake dispatch reads. Same buffer-not-texture rationale as the
    // per-axis resolve (Metal has no portable image-atomic syntax); the blit
    // self-resets the scratch each frame. Created and replaced only by
    // prepareWorldPlacedCast().
    ResourceId worldPlacedScratchId_ = 0;
    Buffer *worldPlacedScratch_ = nullptr;
    std::pair<ResourceId, Texture2D *> worldPlacedResolveDepth_{0, nullptr};
    ivec2 worldPlacedResolveSize_ = ivec2(0, 0);
    // This frame's main-canvas tick casts worldPlacedCasters_ through the pair
    // above, which then has the main canvas's backing size.
    bool worldPlacedCastReady_ = false;

    // Admits this frame's world-placed cast and readies its storage, so the
    // canvas tick never allocates. The admission repeats the bake's own query
    // because the main canvas can lack a component the tick needs; a frame it
    // rejects leaves an existing pair resident.
    void prepareWorldPlacedCast() {
        worldPlacedCastReady_ = false;
        if (frameUsesFiniteCoverage_ || frameData_.shadowsEnabled_ == 0 ||
            worldPlacedCasters_.empty() || mainTextures_ == nullptr || mainPool_ == nullptr ||
            mainRotation_ == nullptr) {
            return;
        }
        const auto behavior =
            IREntity::getComponentOptional<C_TrixelCanvasRenderBehavior>(perAxisCanvasEntity_);
        if (!behavior.has_value() || !behavior.value()->useCameraPositionIso_ ||
            !IREntity::getComponentOptional<C_CanvasSunShadow>(perAxisCanvasEntity_).has_value()) {
            return;
        }
        ensureWorldPlacedResolve(mainTextures_->size_);
        worldPlacedCastReady_ = true;
    }

    // (Re)allocate the scratch SSBO + resolve texture to @p mainSize. Runs only
    // on first use and on a canvas resize, not per frame. One seed dispatch of
    // the blit kernel resets every scratch slot to the empty sentinel without a
    // canvas-sized CPU staging upload (the per-frame blit keeps it reset
    // thereafter). The texture texels that seed dispatch writes are garbage but
    // never observable: the extra bake only runs in frames where the per-frame
    // blit has just rewritten every texel.
    void ensureWorldPlacedResolve(ivec2 mainSize) {
        if (worldPlacedScratch_ != nullptr && worldPlacedResolveSize_ == mainSize) {
            return;
        }
        if (worldPlacedScratch_ != nullptr) {
            IRRender::destroyResource<Buffer>(worldPlacedScratchId_);
            worldPlacedScratch_ = nullptr;
            IRRender::destroyResource<Texture2D>(worldPlacedResolveDepth_.first);
            worldPlacedResolveDepth_ = {0, nullptr};
        }
        const std::size_t count =
            static_cast<std::size_t>(mainSize.x) * static_cast<std::size_t>(mainSize.y);
        auto created = IRRender::createResource<Buffer>(
            nullptr,
            count * sizeof(std::int32_t),
            BUFFER_STORAGE_DYNAMIC,
            BufferTarget::SHADER_STORAGE,
            kBufferIndex_PerAxisResolveScratch
        );
        worldPlacedScratchId_ = created.first;
        worldPlacedScratch_ = created.second;
        worldPlacedResolveSize_ = mainSize;
        worldPlacedResolveDepth_ = IRComponents::detail::makeCanvasDistanceTexture(mainSize);

        worldPlacedBlitProgram_->use();
        worldPlacedScratch_->bindBase(
            BufferTarget::SHADER_STORAGE,
            kBufferIndex_PerAxisResolveScratch
        );
        worldPlacedResolveDepth_.second
            ->bindAsImage(1, TextureAccess::WRITE_ONLY, TextureFormat::R32I);
        IRRender::device()->dispatchCompute(
            IRMath::divCeil(mainSize.x, kBakeSunShadowGroupSize),
            IRMath::divCeil(mainSize.y, kBakeSunShadowGroupSize),
            1
        );
        // ALL, not SHADER_STORAGE: the seed also image-writes the resolve
        // texture, which the per-frame blit image-writes again this frame.
        IRRender::device()->memoryBarrier(BarrierType::ALL);
    }

    // Patch the resident main frame's yaw split for a CARDINAL-layout bake
    // input, then restore the camera split afterward. The resolve
    // textures re-projected their content
    // into the cardinal main-canvas layout, but the resident main frame
    // carries the camera's residual yaw, which would route the bake shader's
    // recovery onto the smooth-yaw inverse meant for the SDF store.
    // subData orphans the UBO on Metal, so re-bind after patching (the
    // in-file convention).
    void patchFrameYawSplit(float visualYaw, float residualYaw, vec4 viewRotation = vec4(0.0f)) {
        voxelFrameDataBuf_->subData(
            offsetof(FrameDataVoxelToCanvas, cameraViewRotation_),
            sizeof(vec4),
            &viewRotation
        );
        voxelFrameDataBuf_
            ->subData(offsetof(FrameDataVoxelToCanvas, visualYaw_), sizeof(float), &visualYaw);
        voxelFrameDataBuf_
            ->subData(offsetof(FrameDataVoxelToCanvas, residualYaw_), sizeof(float), &residualYaw);
        voxelFrameDataBuf_->bindBase(BufferTarget::UNIFORM, kBufferIndex_FrameDataVoxelToCanvas);
    }

    // Scope-guard that restores the shared resident frame's yaw split on
    // destruction, so an early return or exception between
    // patchFrameYawSplit(rasterYaw, 0) and the end of a CARDINAL-layout
    // dispatch block can never leave residualYaw_ = 0 for downstream consumers.
    struct FrameYawRestoreGuard {
        System<BAKE_SUN_SHADOW_MAP> &sys_;
        float visualYaw_, residualYaw_;
        ~FrameYawRestoreGuard() {
            sys_.patchFrameYawSplit(
                visualYaw_,
                residualYaw_,
                IRRender::isSpatialViewEnabled() ? IRRender::getViewRotation() : vec4(0.0f)
            );
        }
    };

    void tick(
        IREntity::EntityId entity,
        const C_TriangleCanvasTextures &canvasTextures,
        const C_CanvasSunShadow &,
        const C_TrixelCanvasRenderBehavior &behavior
    ) {
        if (!behavior.useCameraPositionIso_) {
            return;
        }

        uploadSunFrameData();
        if (frameData_.shadowsEnabled_ == 0) {
            return;
        }

        IR_PROFILE_FUNCTION(IR_PROFILER_COLOR_RENDER);

        if (frameUsesFiniteCoverage_) {
            sunShadowFrameDataBuf_->bindBase(BufferTarget::UNIFORM, kBufferIndex_FrameDataSun);
            sunShadowDepthMap_->bindBase(
                BufferTarget::SHADER_STORAGE,
                kBufferIndex_SunShadowDepthMap
            );
            return;
        }
        clearDepthMap();

        // Bake: each pixel projects into both cascades in one pass. The kernel
        // engages the splat on a cardinal resident frame, the same split the
        // frame upload took from the camera.
        const bool cardinalResidentFrame =
            !IRRender::isSpatialViewEnabled() && IRPrefab::Camera::getYawSplit().second == 0.0f;
        const RasterBakeDispatch mainBake =
            rasterBakeDispatch(cardinalResidentFrame && frameData_.sunSplatMaxTexels_ > 0.0f);
        const RasterBakeDispatch perPixelBake = rasterBakeDispatch(false);
        mainBake.program_->use();
        canvasTextures.getTextureDistances()
            ->bindAsImage(0, TextureAccess::READ_ONLY, TextureFormat::R32I);
        canvasTextures.getTextureEntityIds()
            ->bindAsImage(3, TextureAccess::READ_ONLY, TextureFormat::RG32UI);
        sunShadowDepthMap_->bindBase(BufferTarget::SHADER_STORAGE, kBufferIndex_SunShadowDepthMap);
        voxelFrameDataBuf_->bindBase(BufferTarget::UNIFORM, kBufferIndex_FrameDataVoxelToCanvas);
        sunShadowFrameDataBuf_->bindBase(BufferTarget::UNIFORM, kBufferIndex_FrameDataSun);
        bindFogObservers();
        const int groupsX = IRMath::divCeil(canvasTextures.size_.x, kBakeSunShadowGroupSize);
        const int groupsY = IRMath::divCeil(canvasTextures.size_.y, kBakeSunShadowGroupSize);
        IRRender::device()->dispatchCompute(
            IRMath::divCeil(canvasTextures.size_.x, mainBake.groupSize_),
            IRMath::divCeil(canvasTextures.size_.y, mainBake.groupSize_),
            1
        );
        IRRender::device()->memoryBarrier(BarrierType::SHADER_STORAGE);

        // Smooth camera Z-yaw: bake per-axis voxel sun shadows from the
        // screen-space resolve texture RESOLVE_PER_AXIS_SCREEN_DEPTH produced.
        // The resolve scattered the three face-local per-axis canvases into the
        // main canvas's cardinal distance layout (front-most per screen pixel),
        // so we cast it through the SAME cardinal path as the main canvas
        // (perAxisRoute stays 0, recovery via trixelCanvasPixelToWorld3D) — no
        // shader change, just a second source texture. This is what fixed the
        // cross-face self-occlusion: the per-screen-pixel flattening the
        // raw face-local store lacked. The per-axis RECEIVE
        // (COMPUTE_SUN_SHADOW, perAxisCellToWorld3DSubCell) recovers the
        // lattice origin PLUS the encoding's sub-cell frac, so the resolve
        // applies that same frac before it emits — but the agreement is
        // only as fine as the destination layout: the resolve deposits into an
        // INTEGER cardinal layout at effSub resolution, so the frac survives to
        // 1/effSub of a world cell and at effSub == 1 it is quantized away
        // entirely. Fractionally-positioned per-axis content at effSub == 1
        // therefore still casts from its lattice cell while receiving at its
        // true sub-cell position — a residual bounded by half a world cell,
        // documented in docs/design/per-axis-sun-shadow-resolve.md, not a
        // regression this dispatch can close without a finer layout. If the
        // resolve stage is not registered, resolveDepth_ stays cleared to the
        // empty sentinel (component allocate) so this dispatch casts nothing —
        // graceful no-op, not corruption. Cardinal (residualYaw == 0) is
        // byte-identical: the per-axis canvases are only allocated while
        // rotating, so this branch never runs at a cardinal.
        if (entity == perAxisCanvasEntity_ && perAxisCanvases_ != nullptr &&
            perAxisCanvases_->isAllocated()) {
            // The resolve texture is CARDINAL-layout — zero the resident
            // frame's residual for this dispatch so the bake shader keeps the
            // cardinal recovery, then restore the camera split for
            // downstream consumers (COMPUTE_SUN_SHADOW's smooth receive).
            const float cameraVisualYaw =
                IRRender::isSpatialViewEnabled() ? 0.0f : IRPrefab::Camera::getYaw();
            const auto [cameraRasterYaw, cameraResidualYaw] =
                IRPrefab::Camera::computeYawSplit(cameraVisualYaw);
            patchFrameYawSplit(cameraRasterYaw, 0.0f);
            const FrameYawRestoreGuard restoreGuard{*this, cameraVisualYaw, cameraResidualYaw};
            // This resolve reuses the cardinal recovery (residualYaw == 0), which
            // would spuriously engage the coverage splat; the per-axis
            // resolve is already footprint-dense, so gate it off
            // structurally for this dispatch (byte-identical to master).
            patchSunSplatRadius(0.0f);
            const SunSplatRestoreGuard splatGuard{*this, frameData_.sunSplatMaxTexels_};
            patchFogCasterPrecut(1);
            const FogCasterPrecutRestoreGuard fogPrecutGuard{*this};
            // resolveDepth_ is allocated at the main canvas size, so dispatch
            // over canvasTextures.size_ (same domain as the main bake above).
            perPixelBake.program_->use();
            perAxisCanvases_->resolveDepth_.second
                ->bindAsImage(0, TextureAccess::READ_ONLY, TextureFormat::R32I);
            IRRender::device()->dispatchCompute(groupsX, groupsY, 1);
            IRRender::device()->memoryBarrier(BarrierType::SHADER_STORAGE);
            // Restore the main-canvas distance image so the persistent Metal
            // image-binding table doesn't dangle when release() frees the
            // resolve texture (mirrors the COMPUTE_SUN_SHADOW per-axis restore).
            canvasTextures.getTextureDistances()
                ->bindAsImage(0, TextureAccess::READ_ONLY, TextureFormat::R32I);
        }

        // World sun-shadow CAST for opt-in world-placed detached re-voxelize
        // solids through resolve-then-bake. Mirrors the
        // per-axis resolve precedent above: scatter every caster's model-frame
        // distances into ONE shared main-canvas-layout scratch (lifted to world
        // by its cell origin), blit to the resolve texture, then ONE extra bake
        // dispatch through the same cardinal recovery as the main canvas. The
        // resolve texture is imageStore-written (real texture memory), so the
        // bake's read works on Metal — unlike the canvases' own imageAtomicMin
        // distance textures, whose data lives behind the image-atomic scratch
        // indirection and reads empty in a second in-tick bake dispatch. A direct
        // second bake therefore cannot consume them. Requires a
        // voxel main canvas (the frame restore below re-authors its UBO state),
        // which prepareWorldPlacedCast() admitted.
        if (entity == perAxisCanvasEntity_ && worldPlacedCastReady_) {
            // Author the MAIN frame fresh so the scatter's output projection
            // (main canvas size, camera raster yaw, camera pan) is known-good
            // regardless of which canvas STAGE_1 left resident. Byte-identical
            // content to what the main bake above already read.
            restoreMainCanvasVoxelFrame(
                voxelFrameScratch_,
                voxelFrameDataBuf_,
                mainTextures_,
                mainPool_,
                mainRotation_
            );
            // Passes 1–3 below project / recover through the CARDINAL layout
            // (the scatter reads rasterYaw only; pass 3's bake recovery must
            // not take the smooth-yaw branch) — zero the resident residual for
            // the block and restore the camera split at the end.
            const float cameraVisualYaw =
                IRRender::isSpatialViewEnabled() ? 0.0f : IRPrefab::Camera::getYaw();
            const auto [cameraRasterYaw, cameraResidualYaw] =
                IRPrefab::Camera::computeYawSplit(cameraVisualYaw);
            patchFrameYawSplit(cameraRasterYaw, 0.0f);
            const FrameYawRestoreGuard restoreGuard{*this, cameraVisualYaw, cameraResidualYaw};
            patchFogCasterPrecut(1);
            const FogCasterPrecutRestoreGuard fogPrecutGuard{*this};
            // NOTE: unlike the per-axis resolve above, the coverage splat
            // is left ENGAGED for pass 3's bake. The world-placed re-voxelize
            // cast's resolve texture carries the SAME screen-space point-scatter
            // as the main canvas (its sun-UV projection undersamples grazing
            // surfaces identically), so the splat is load-bearing here — measured
            // on shadow_overlay_floor, gating it off shatters the cube's cast to
            // 10 components (r6 splat → 1). The splat reuses the cardinal recovery
            // (residualYaw == 0) at every yaw, which is intentional: the cube's
            // cast is a coverage fix, not part of invariant #1's per-axis /
            // smooth-yaw byte-identity. See docs/design/sun-shadow-bake-coverage.md.

            // Slot 16 is free after voxel rasterization; restore its owner before leaving.
            worldPlacedScatterProgram_->use();
            worldPlacedScratch_->bindBase(
                BufferTarget::SHADER_STORAGE,
                kBufferIndex_PerAxisResolveScratch
            );
            const vec4 viewToWorld = IRPrefab::Camera::getRotationQuat();
            for (const auto &caster : worldPlacedCasters_) {
                const DetachedShadowFrame casterFrame{
                    vec4(
                        caster.worldCellOffset_,
                        static_cast<float>(IRMath::max(caster.textures_->renderedSubdivisions_, 1))
                    ),
                    viewToWorld,
                    ivec4(caster.fogBody_ ? 1 : 0, frameData_.fogCeilingEnabled_.x, 0, 0)
                };
                detachedShadowFrameBuf_->subData(0, sizeof(casterFrame), &casterFrame);
                detachedShadowFrameBuf_->bindBase(
                    BufferTarget::UNIFORM,
                    kBufferIndex_RevoxelizeDetachedParams
                );
                bindFogObservers();
                caster.textures_->getTextureDistances()
                    ->bindAsImage(0, TextureAccess::READ_ONLY, TextureFormat::R32I);
                IRRender::device()->dispatchCompute(
                    IRMath::divCeil(caster.textures_->size_.x, kBakeSunShadowGroupSize),
                    IRMath::divCeil(caster.textures_->size_.y, kBakeSunShadowGroupSize),
                    1
                );
            }
            IRRender::device()->memoryBarrier(BarrierType::SHADER_STORAGE);
            revoxelizeParamsBuf_->bindBase(
                BufferTarget::UNIFORM,
                kBufferIndex_RevoxelizeDetachedParams
            );

            // Pass 2 — blit the scratch into the resolve texture (and self-reset
            // the scratch for next frame). Shares the per-axis blit kernel.
            worldPlacedBlitProgram_->use();
            worldPlacedScratch_->bindBase(
                BufferTarget::SHADER_STORAGE,
                kBufferIndex_PerAxisResolveScratch
            );
            worldPlacedResolveDepth_.second
                ->bindAsImage(1, TextureAccess::WRITE_ONLY, TextureFormat::R32I);
            IRRender::device()->dispatchCompute(groupsX, groupsY, 1);
            IRRender::device()->memoryBarrier(BarrierType::ALL);

            // Pass 3 — ONE extra bake of the main-layout resolve texture through
            // the unchanged cardinal recovery (the per-axis resolveDepth_ bake
            // above is the in-file precedent). Re-bind the bake's full set: the
            // scratch aliased slot 28 and the UBO was orphaned by the subData.
            const RasterBakeDispatch worldPlacedBake =
                rasterBakeDispatch(frameData_.sunSplatMaxTexels_ > 0.0f);
            worldPlacedBake.program_->use();
            sunShadowDepthMap_->bindBase(
                BufferTarget::SHADER_STORAGE,
                kBufferIndex_SunShadowDepthMap
            );
            voxelFrameDataBuf_->bindBase(
                BufferTarget::UNIFORM,
                kBufferIndex_FrameDataVoxelToCanvas
            );
            sunShadowFrameDataBuf_->bindBase(BufferTarget::UNIFORM, kBufferIndex_FrameDataSun);
            bindFogObservers();
            worldPlacedResolveDepth_.second
                ->bindAsImage(0, TextureAccess::READ_ONLY, TextureFormat::R32I);
            IRRender::device()->dispatchCompute(
                IRMath::divCeil(canvasTextures.size_.x, worldPlacedBake.groupSize_),
                IRMath::divCeil(canvasTextures.size_.y, worldPlacedBake.groupSize_),
                1
            );
            IRRender::device()->memoryBarrier(BarrierType::SHADER_STORAGE);
            // Restore the main-canvas distance image so the persistent Metal
            // image-binding table doesn't dangle (mirrors the per-axis restore).
            canvasTextures.getTextureDistances()
                ->bindAsImage(0, TextureAccess::READ_ONLY, TextureFormat::R32I);
        }
    }

    // Collect world-placed detached re-voxelize solids for the cast resolve;
    // screenLocked_ canvases opt out. Iterates C_EntityCanvas — the same
    // component the composite
    // (ENTITY_CANVAS_TO_FRAMEBUFFER) reads screenLocked_ off — and
    // captures each world-placed canvas's distance texture + the world cell origin
    // PROPAGATE_CANVAS_ROTATION stamped on its C_CanvasLocalRotation (the same
    // propagated values the world-receive path consumes, so cast and receive share
    // one world origin per frame). Once per frame in beginTick (few canvases),
    // so the per-canvas getComponentOptional is canvas iteration, not the
    // per-voxel ECS footgun.
    void gatherWorldPlacedCasters() {
        worldPlacedCasters_.clear();
        const auto include = IREntity::getArchetype<C_EntityCanvas>();
        auto nodes = IREntity::queryArchetypeNodesSimple(include);
        for (auto *node : nodes) {
            auto &canvases = IREntity::getComponentData<C_EntityCanvas>(node);
            for (int i = 0; i < node->length_; ++i) {
                const C_EntityCanvas &entityCanvas = canvases[i];
                if (entityCanvas.screenLocked_ || !entityCanvas.visible_ ||
                    entityCanvas.fogHidden_ ||
                    entityCanvas.canvasEntity_ == IREntity::kNullEntity) {
                    continue;
                }
                auto textures = IREntity::getComponentOptional<C_TriangleCanvasTextures>(
                    entityCanvas.canvasEntity_
                );
                auto rotation = IREntity::getComponentOptional<C_CanvasLocalRotation>(
                    entityCanvas.canvasEntity_
                );
                if (!textures.has_value() || !rotation.has_value()) {
                    continue;
                }
                // Only the re-voxelize path is world-placeable (the octahedral-
                // snap deform recovers pos differently — see buildVoxelFrameData);
                // skip canvases whose propagation hasn't run yet this frame.
                const C_CanvasLocalRotation &rot = *rotation.value();
                if (!rot.worldPlaced_ || !rot.reVoxelize_ || !rot.isDetached()) {
                    continue;
                }
                worldPlacedCasters_.push_back(
                    {textures.value(),
                     rot.worldCellOffset_ + IRMath::rotateVectorByQuat(
                                                textures.value()->renderedCellOffset_,
                                                IRPrefab::Camera::getRotationQuat()
                                            ),
                     IRPrefab::Fog::subjectClass(node->entities_[i]) !=
                         IRPrefab::Fog::FogSubjectClass::FIELD}
                );
            }
        }
    }

    void endTick() {
        if (frameUsesFiniteCoverage_ && frameData_.shadowsEnabled_ != 0) {
            // Every overlapped tile of a stood-down frame lost its records, so
            // no receiver could query a hierarchy.
            if (!exactStandDown_.active_) {
                buildOverflowHierarchy();
            }
            sampleRecordDemand();
        }
        coverageFrameOpen_ = false;
        voxelFacePassFrameCursor_ = 0;
    }

    // The allocator owns the capacity word; a fresh allocation is never encoded,
    // so this write lands directly on both backends.
    void writeRecordCapacityWord() {
        const std::uint32_t capacity = recordLayout_.capacity_;
        sunShadowDepthMap_->subData(
            std::size_t(IRPrefab::SunShadow::kSourceFaceCapacityOffset) * sizeof(std::uint32_t),
            sizeof(capacity),
            &capacity
        );
    }

    // Replaces the pool storage at @p capacity records. Queued frames keep
    // the old storage; the next clear initializes the new one.
    void resizeRecordPool(std::uint32_t capacity) {
        IR_ASSERT(
            capacity == IRPrefab::SunShadow::kExactStandDownCapacity ||
                IRPrefab::SunShadow::sourceFaceCapacityValid(capacity),
            "Sun record capacity must be a power of two up to the dispatch limit"
        );
        recordLayout_.capacity_ = capacity;
        sunShadowDepthMap_->resize(recordLayout_.bufferBytes());
        writeRecordCapacityWord();
    }

    // Restarts pool sizing at @p capacity records under @p ceiling, ending a
    // stand-down in progress. Both must be valid capacities, capacity at most
    // the ceiling.
    void restartRecordPool(std::uint32_t capacity, std::uint32_t ceiling) {
        recordCapacityCeiling_ = ceiling;
        recordGrownCapacity_ = capacity;
        exactStandDown_ = {};
        if (capacity != recordLayout_.capacity_) {
            resizeRecordPool(capacity);
        }
    }

    void sampleRecordDemand() {
        IRRender::device()->memoryBarrier(BarrierType::BUFFER_UPDATE);
        recordDemandRing_.sample(sunShadowDepthMap_, recordLayout_.capacity_);
    }

    // Drains completed demand samples, then grows the pool, stands the exact
    // searches down or brings them back before the frame's clear, so a resize
    // never races the frame that measured the demand. The stand-down counts
    // samples, so it steps once per sample; growth takes the largest.
    void applyRecordDemand() {
        using namespace IRPrefab::SunShadow;
        std::uint32_t demand = 0;
        bool sampled = false;
        recordDemandRing_.drainCompleted(
            IRRender::device()->completedSubmissionSerial(),
            [&](const SourceFaceDemandSample &sample) {
                if (sample.exhausted()) {
                    ++recordExhaustedSamples_;
                }
                recordDemandPeak_ = IRMath::max(recordDemandPeak_, sample.requested_);
                recordDemandSampledFrame_ = IRMath::max(recordDemandSampledFrame_, sample.frame_);
                demand = IRMath::max(demand, sample.requested_);
                exactStandDown_ =
                    nextExactStandDown(exactStandDown_, sample.requested_, recordCapacityCeiling_);
                sampled = true;
            }
        );
        if (!sampled) {
            return;
        }
        const std::uint32_t grown =
            grownSourceFaceCapacity(demand, recordGrownCapacity_, recordCapacityCeiling_);
        const bool grew = grown != recordGrownCapacity_;
        recordGrownCapacity_ = grown;
        if (!grew && demand > grown && !recordCeilingWarned_) {
            recordCeilingWarned_ = true;
            IR_LOG_WARN(
                "SUN-RECORD-POOL exhausted at ceiling {} records: requested={} sampled_frame={}; "
                "receivers overlapped by the lost records answer from the sampled layers",
                grown,
                demand,
                recordDemandSampledFrame_
            );
        }
        const std::uint32_t capacity = exactStandDown_.active_ ? kExactStandDownCapacity : grown;
        if (capacity == recordLayout_.capacity_) {
            return;
        }
        const std::uint32_t previous = recordLayout_.capacity_;
        const auto resizeStart = IRProfile::SteadyClock::now();
        resizeRecordPool(capacity);
        const auto resizeMicroseconds = std::chrono::duration_cast<std::chrono::microseconds>(
                                            IRProfile::SteadyClock::now() - resizeStart
        )
                                            .count();
        ++recordCapacityChanges_;
        if (exactStandDown_.active_ || previous == kExactStandDownCapacity) {
            IR_LOG_INFO(
                "SUN-RECORD-POOL exact searches {}: requested={} ceiling={} capacity {} -> {} "
                "sampled_frame={} applied_frame={} resize_us={}",
                exactStandDown_.active_ ? "stand down" : "resume",
                demand,
                recordCapacityCeiling_,
                previous,
                capacity,
                recordDemandSampledFrame_,
                recordDemandRing_.frames() + 1,
                resizeMicroseconds
            );
        } else {
            IR_LOG_INFO(
                "SUN-RECORD-POOL grown {} -> {} records ({} bytes) requested={} sampled_frame={} "
                "applied_frame={} resize_us={}",
                previous,
                capacity,
                recordLayout_.bufferBytes(),
                demand,
                recordDemandSampledFrame_,
                recordDemandRing_.frames() + 1,
                resizeMicroseconds
            );
        }
    }

    // The whole-frame upload is the one publisher of the record pool's word
    // count, taken from the live layout, so no upload can carry the bound of a
    // pool that has since been resized. subData can orphan the Metal buffer;
    // every dispatch that reads the frame binds it afterwards.
    void uploadSunFrameData() {
        frameData_.sunRecordBufferWords_ = recordLayout_.bufferWords();
        sunShadowFrameDataBuf_->subData(0, sizeof(frameData_), &frameData_);
    }

    // Opens the finite-coverage frame's pool. Growth precedes the upload: the
    // clear and every producer after it address the pool through the word
    // count that upload publishes.
    void openRecordPoolFrame() {
        if (frameData_.shadowsEnabled_ != 0) {
            applyRecordDemand();
        }
        uploadSunFrameData();
        if (frameData_.shadowsEnabled_ != 0) {
            clearDepthMap();
        }
    }

    // Leaves group records by Morton cell of their bounds centres. The unordered
    // build supplies the root extent the cells divide, a counting sort orders
    // record IDs by cell, and the queryable build reads records through that
    // order. Leaf membership changes traversal cost, never answers.
    void buildOverflowHierarchy() {
        using namespace IRPrefab::SunShadow;
        hierarchyProgram_->use();
        sunShadowDepthMap_->bindBase(BufferTarget::SHADER_STORAGE, kBufferIndex_SunShadowDepthMap);
        sunShadowFrameDataBuf_->bindBase(BufferTarget::UNIFORM, kBufferIndex_FrameDataSun);
        buildHierarchyLevels(false);
        const std::uint32_t recordGroups =
            IRMath::divCeil(recordLayout_.capacity_, kSourceFaceHierarchyWorkgroupSize);
        dispatchHierarchyPass(hierarchyOrderFrames_[0], recordGroups);
        dispatchHierarchyPass(hierarchyOrderFrames_[1], 1u);
        dispatchHierarchyPass(hierarchyOrderFrames_[2], recordGroups);
        buildHierarchyLevels(true);
        revoxelizeParamsBuf_->bindBase(
            BufferTarget::UNIFORM,
            kBufferIndex_RevoxelizeDetachedParams
        );
    }

    // Immutable pass parameters avoid Metal subData orphaning between dispatches.
    // Record and leaf-subtree counts outgrow the per-axis group cap at grown
    // capacities, so every pass folds into the shared 2D grid the kernel flattens.
    void dispatchHierarchyPass(Buffer *frame, std::uint32_t groups) {
        frame->bindBase(BufferTarget::UNIFORM, kBufferIndex_RevoxelizeDetachedParams);
        const ivec2 grid = voxelDispatchGridForCount(static_cast<int>(groups));
        IRRender::device()->dispatchCompute(grid.x, grid.y, 1);
        IRRender::device()->memoryBarrier(BarrierType::SHADER_STORAGE);
    }

    void buildHierarchyLevels(bool ordered) {
        const int passes = recordLayout_.buildPasses();
        for (int pass = 0; pass < passes; ++pass) {
            dispatchHierarchyPass(
                hierarchyFrames_[ordered ? 1 : 0][pass],
                recordLayout_.buildGroups(pass)
            );
        }
    }

    void beginTick() {
        // The diagnostic program compiles only once a creation opts in, so the
        // default startup links one bake program.
        if (retainSecondPrimaryDepth_ && bakeSecondDepthProgram_ == nullptr) {
            bakeSecondDepthProgram_ = IRRender::createNamedResource<ShaderProgram>(
                                          "BakeSunShadowMapSecondDepthProgram",
                                          std::vector{ShaderStage{
                                              IRRender::kFileCompBakeSunShadowMapSecondDepth,
                                              ShaderType::COMPUTE
                                          }}
            ).second;
        }
        beginVoxelFaceCoverage();
        if (sunShadowFrameDataBuf_ == nullptr) {
            sunShadowFrameDataBuf_ =
                IRRender::getNamedResource<Buffer>("ComputeSunShadowFrameData");
        }

        // Resolve the main canvas + its per-axis voxel canvases. Done
        // before the shadowsEnabled early-return so the pointer is always fresh.
        const auto main = IRPrefab::PerAxisCanvas::resolveMainCanvas();
        perAxisCanvasEntity_ = main.entity_;
        perAxisCanvases_ = main.perAxis_;

        // World sun-shadow cast: gather opt-in world-placed detached
        // re-voxelize solids + resolve the main canvas's voxel-frame inputs (for
        // the pre-scatter main-frame author). Done before the shadowsEnabled
        // early-return so the list is always fresh (tick won't cast when shadows
        // are off anyway). The query + per-canvas getComponentOptional are
        // once-per-frame canvas iteration (few canvases), not the per-voxel ECS
        // footgun — same pattern as SunShadow::resolveSun().
        gatherWorldPlacedCasters();
        {
            // Surface the caster count and widened shadow-feeder
            // AABB on the perf HUD's CULL block (same GpuStageTiming counter
            // pattern as COMPUTE_LIGHT_VOLUME's lightsSeeded_/lightsEligible_).
            // Uses the canonical gated helper (frameShadowFeederParams()) so
            // the reported extent collapses to the plain (no-widen) cull
            // viewport when shadows are off, matching every other feeder
            // consumer's convention.
            auto &timing = IRRender::gpuStageTiming();
            timing.worldPlacedCasterCount_ = static_cast<std::uint32_t>(worldPlacedCasters_.size());
            const IsoBounds2D feederVp = IRPrefab::SunShadow::shadowFeederCullViewport(
                0,
                IRPrefab::SunShadow::frameShadowFeederParams(),
                cullViewport_->viewport_
            );
            timing.shadowFeederMin_ = feederVp.min_;
            timing.shadowFeederMax_ = feederVp.max_;
        }
        resolveMainCanvasVoxelFrameInputs(
            perAxisCanvasEntity_,
            &mainTextures_,
            &mainPool_,
            &mainRotation_
        );

        if (!frameUsesFiniteCoverage_) {
            updateSunFrameData();
        }
        prepareWorldPlacedCast();
    }

    void updateSunFrameData() {
        const IRPrefab::SunShadow::ResolvedSun sun = IRPrefab::SunShadow::resolveSun();
        vec3 sunDir = sun.direction_;
        const float sunLen = IRMath::length(sunDir);
        if (sunLen > 0.0f) {
            sunDir /= sunLen;
        }
        frameData_.sunDirection_ = vec4(sunDir, 0.0f);
        frameData_.sunIntensity_ = sun.intensity_;
        frameData_.sunAmbient_ = sun.ambient_;
        frameData_.shadowsEnabled_ = sun.shadowsEnabled_ ? 1 : 0;
        frameData_.aoEnabled_ = sun.aoEnabled_ ? 1 : 0;
        frameData_.sunCasterViewToWorld_ = IRPrefab::Camera::getRotationQuat();
        frameData_.sunBasisU_.w = frameUsesFiniteCoverage_ ? 1.0f : 0.0f;
        if (frameData_.shadowsEnabled_ == 0) {
            return;
        }

        vec3 uHat, vHat;
        IRMath::buildOrthonormalBasis(sunDir, uHat, vHat);
        frameData_.sunBasisU_ = vec4(uHat, frameData_.sunBasisU_.w);
        frameData_.sunBasisV_ =
            vec4(vHat, retainSecondPrimaryDepth_ && !frameUsesFiniteCoverage_ ? 1.0f : 0.0f);

        const IRRender::CullViewportState &cull = cullViewport_->viewport_;
        const ivec2 canvasSize = cull.canvasSize_;
        const IsoBounds2D isoBounds = cull.isoViewportForCanvas(canvasSize, 0);

        const auto &cascadeRanges = IRPrefab::SunShadow::kSunCascadeDepthRanges;

        const vec3 sweep = -sunDir * kSunShadowMaxDistance;
        // isoPixelToPos3D returns corners in the rasterYaw-rotated canvas
        // frame; sunBakeFrustumUVBounds lifts them into world frame
        // (rotateCardinalZInv) before the per-cascade AABB sweep, so both sides
        // share the same coordinate frame. No-op at rasterYaw == 0.
        const auto cardinalIndex = IRMath::rasterYawCardinalIndex(IRPrefab::Camera::getRasterYaw());

        const vec4 cameraViewRotation = IRRender::getViewRotation();
        for (int ci = 0; ci < kSunShadowCascadeCount; ++ci) {
            const IRPrefab::SunShadow::SunShadowCascadeFit fit =
                IRPrefab::SunShadow::fitSunShadowCascade(
                    isoBounds,
                    cascadeRanges[ci].min_,
                    cascadeRanges[ci].max_,
                    uHat,
                    vHat,
                    sunDir,
                    cardinalIndex,
                    sweep,
                    IRRender::isSpatialViewEnabled() ? &cameraViewRotation : nullptr
                );

            if (ci == 0) {
                frameData_.cascadeOriginUV_0_ = fit.origin_;
                frameData_.cascadeTexelSize_0_ = fit.texelSize_;
                frameData_.sunBufferOriginUV_ = fit.origin_;
                frameData_.sunBufferTexelSize_ = fit.texelSize_;
            } else {
                frameData_.cascadeOriginUV_1_ = fit.origin_;
                frameData_.cascadeTexelSize_1_ = fit.texelSize_;
            }
        }
        frameData_.cascadeSplitDepth_ = IRPrefab::SunShadow::kCascadeSplitDepth;
        frameData_.cascadeCount_ = kSunShadowCascadeCount;

        // coverage-splat radius / kill switch. c_bake_sun_shadow_map
        // atomicMin's each caster's depth into a (2·r+1)² box to fill the
        // point-scattered cast-shadow holes; the atomicMin makes it a no-op where
        // geometry is already dense (saturated-host byte-identity). This resident
        // value drives the legacy cardinal main-canvas bake AND the world-placed
        // cast resolve (whose cast carries the same defect). The finite-coverage
        // analytic-caster bake and PER-AXIS resolve dispatch zero it via
        // patchSunSplatRadius. Set 0 here to force the exact single-write
        // path everywhere (the byte-identity backstop). See
        // docs/design/sun-shadow-bake-coverage.md.
        frameData_.sunSplatMaxTexels_ = static_cast<float>(kSunSplatMaxTexels);
        // The receiver's shadow-throw window reads the SAME sweep distance the
        // feeder / bake AABB use, so a baked caster is receivable at its full
        // throw and the two cannot drift.
        frameData_.sunMaxShadowThrow_ = kSunShadowMaxDistance;
    }

    // The slab planes clear through two contiguous device fills: every min
    // plane to the empty sentinel, every max plane to zero, which sits below
    // every packed depth with the overflow bit clear. Nothing to fill at zero
    // slots. The capacity word lies past both ranges, so neither fill touches it.
    void clearDepthSlabPlanes() {
        using IRPrefab::SunShadow::kSunDepthSlabMaxPlanesOffset;
        using IRPrefab::SunShadow::kSunDepthSlabMinPlanesOffset;
        using IRPrefab::SunShadow::kSunDepthSlabPlanesWords;
        if (kSunDepthSlabPlanesWords == 0u) {
            return;
        }
        const std::size_t planesBytes =
            std::size_t(kSunDepthSlabPlanesWords) * sizeof(std::uint32_t);
        IRRender::device()->fillBuffer(
            sunShadowDepthMap_,
            std::size_t(kSunDepthSlabMinPlanesOffset) * sizeof(std::uint32_t),
            planesBytes,
            0xFF
        );
        IRRender::device()->fillBuffer(
            sunShadowDepthMap_,
            std::size_t(kSunDepthSlabMaxPlanesOffset) * sizeof(std::uint32_t),
            planesBytes,
            0x00
        );
    }

    void clearDepthMap() {
        clearDepthSlabPlanes();
        // Clear the full depth map (both cascades) to 0xFFFFFFFF.
        clearProgram_->use();
        sunShadowDepthMap_->bindBase(BufferTarget::SHADER_STORAGE, kBufferIndex_SunShadowDepthMap);
        sunShadowFrameDataBuf_->bindBase(BufferTarget::UNIFORM, kBufferIndex_FrameDataSun);
        const int totalClearDim = kSunShadowMapDim;
        const int clearGroupsX = IRMath::divCeil(totalClearDim, kBakeSunShadowGroupSize);
        // Y covers kSunShadowMapDim * kSunShadowCascadeCount rows — cascades
        // are stacked vertically in the 1024×2048 linearised buffer.
        const int clearGroupsY =
            IRMath::divCeil(totalClearDim * kSunShadowCascadeCount, kBakeSunShadowGroupSize);
        IRRender::device()->dispatchCompute(clearGroupsX, clearGroupsY, 1);
        IRRender::device()->memoryBarrier(BarrierType::SHADER_STORAGE);
    }

    // All voxel canvases share one clear and one cascade frame.
    bool beginVoxelFaceCoverage() {
        if (coverageFrameOpen_)
            return frameUsesFiniteCoverage_;
        coverageFrameOpen_ = true;
        cullViewport_ = &IRRender::cullViewportSingleton();
        // Particle producers still publish casters through the canvas depth input.
        frameUsesFiniteCoverage_ =
            voxelFaceCoverage_ &&
            findSystem(RENDER_STATELESS_PARTICLES_TO_TRIXEL) == kNullSystemId &&
            findSystem(RENDER_GPU_PARTICLES_TO_TRIXEL) == kNullSystemId;
        refreshFogCeilingFrame();
        if (!frameUsesFiniteCoverage_)
            return false;
        analyticCasterReady_ = false;
        if (sunShadowFrameDataBuf_ == nullptr) {
            sunShadowFrameDataBuf_ =
                IRRender::getNamedResource<Buffer>("ComputeSunShadowFrameData");
        }
        const auto mainCanvas = IRRender::getCanvas("main");
        const auto textures = IREntity::getComponentOptional<C_TriangleCanvasTextures>(mainCanvas);
        if (textures.has_value()) {
            IRRender::updateCullViewport(
                *cullViewport_,
                IRRender::getEffectiveCameraIso(),
                IRRender::getCameraZoom(),
                IRPrefab::CanvasCoverage::logicalSize(mainCanvas, textures.value()->size_)
            );
        }
        updateSunFrameData();
        openRecordPoolFrame();
        return true;
    }

    // Grows only at a new per-frame high-water mark of voxel-face casts.
    Buffer &acquireVoxelFacePassFrames() {
        if (voxelFacePassFrameCursor_ == voxelFacePassFrames_.size()) {
            voxelFacePassFrames_.push_back(
                IRRender::createNamedResource<Buffer>(
                    "VoxelSunFacePassFrames" + std::to_string(voxelFacePassFrames_.size()),
                    nullptr,
                    sizeof(VoxelSunFacePassFrames),
                    BUFFER_STORAGE_DYNAMIC,
                    BufferTarget::UNIFORM,
                    kBufferIndex_RevoxelizeDetachedParams
                )
                    .second
            );
        }
        return *voxelFacePassFrames_[voxelFacePassFrameCursor_++];
    }

    // Positions/colors remain resident only until the next canvas upload.
    void bakeVoxelFaces(
        int count,
        Buffer &chunkVisibility,
        int subdivisions,
        const C_CanvasLocalRotation &rotation,
        vec3 rasterCellOffset = vec3(0.0f),
        bool perAxisRaster = false
    ) {
        if (frameData_.shadowsEnabled_ == 0 || count == 0 ||
            (rotation.isDetached() && !rotation.castsWorldShadow_)) {
            return;
        }
        const ivec2 grid = voxelDispatchGridForCount(IRMath::divCeil(count, 64));
        const bool rigidSource = rotation.isDetached() && !rotation.reVoxelize_;
        const vec4 cameraRotation = IRPrefab::Camera::getRotationQuat();
        const vec4 orientation = rigidSource ? IRMath::quatMul(cameraRotation, rotation.rotation_)
                                 : rotation.isDetached() ? cameraRotation
                                                         : vec4(0.0f, 0.0f, 0.0f, 1.0f);
        const VoxelSunFaceFrame params{
            vec4(
                rotation.isDetached()
                    ? rotation.worldGeometryOrigin() +
                          IRMath::rotateVectorByQuat(rasterCellOffset, cameraRotation)
                    : vec3(0.0f),
                perAxisRaster ? 1.0f : 0.0f
            ),
            orientation,
            ivec4(
                count,
                grid.x,
                subdivisions,
                rigidSource             ? 2
                : rotation.isDetached() ? 1
                                        : 0
            ),
            ivec4(0, grid.x * grid.y, 0, 0)
        };
        const std::size_t groups = static_cast<std::size_t>(params.admission_.y);
        if (voxelFaceAdmissionGroups_ < groups) {
            voxelFaceAdmissionGroups_ = groups;
            voxelFaceAdmissionScratch_->resize((groups + 2) * sizeof(std::uint32_t));
        }
        if (voxelIndirectBuf_ == nullptr) {
            voxelIndirectBuf_ = IRRender::getNamedResourceOrNull<Buffer>("IndirectDispatchParams");
        }
        chunkVisibility.bindBase(BufferTarget::SHADER_STORAGE, kBufferIndex_ChunkVisibility);
        sunShadowFrameDataBuf_->bindBase(BufferTarget::UNIFORM, kBufferIndex_FrameDataSun);
        sunShadowDepthMap_->bindBase(BufferTarget::SHADER_STORAGE, kBufferIndex_SunShadowDepthMap);
        voxelFaceAdmissionScratch_->bindBase(
            BufferTarget::SHADER_STORAGE,
            kBufferIndex_SunFaceAdmissionScratch
        );
        bindFogObservers();
        voxelFaceProgram_->use();

        VoxelSunFacePassFrames frames{};
        for (std::size_t pass = 0; pass < frames.slots_.size(); ++pass) {
            frames.slots_[pass].frame_ = params;
            frames.slots_[pass].frame_.admission_.x = static_cast<int>(pass);
        }
        Buffer &passFrames = acquireVoxelFacePassFrames();
        passFrames.subData(0, sizeof(frames), &frames);
        const std::array<ivec2, 3> passGrids{grid, ivec2(1, 1), grid};
        for (std::size_t pass = 0; pass < passGrids.size(); ++pass) {
            passFrames.bindRange(
                BufferTarget::UNIFORM,
                kBufferIndex_RevoxelizeDetachedParams,
                static_cast<std::ptrdiff_t>(pass * VoxelSunFacePassFrames::kStride),
                sizeof(VoxelSunFaceFrame)
            );
            IRRender::device()->dispatchCompute(passGrids[pass].x, passGrids[pass].y, 1);
            IRRender::device()->memoryBarrier(BarrierType::SHADER_STORAGE);
        }
        revoxelizeParamsBuf_->bindBase(
            BufferTarget::UNIFORM,
            kBufferIndex_RevoxelizeDetachedParams
        );
        if (voxelIndirectBuf_ != nullptr) {
            voxelIndirectBuf_->bindBase(
                BufferTarget::SHADER_STORAGE,
                kBufferIndex_IndirectDispatchParams
            );
        }
    }

    static SystemId create() {
        IRRender::ensureCullViewportSingleton();
        IRRender::createNamedResource<ShaderProgram>(
            "ClearSunShadowMapProgram",
            std::vector{ShaderStage{IRRender::kFileCompClearSunShadowMap, ShaderType::COMPUTE}}
        );
        IRRender::createNamedResource<ShaderProgram>(
            "BakeSunShadowMapProgram",
            std::vector{ShaderStage{IRRender::kFileCompBakeSunShadowMap, ShaderType::COMPUTE}}
        );
        // World-placed detached cast resolve. The blit reuses the
        // per-axis kernel FILE under a bake-owned program name so the cast does
        // not depend on RESOLVE_PER_AXIS_SCREEN_DEPTH being registered.
        IRRender::createNamedResource<ShaderProgram>(
            "ResolveWorldPlacedDepthProgram",
            std::vector{
                ShaderStage{IRRender::kFileCompResolveWorldPlacedDepth, ShaderType::COMPUTE}
            }
        );
        IRRender::createNamedResource<ShaderProgram>(
            "WorldPlacedDepthBlitProgram",
            std::vector{ShaderStage{IRRender::kFileCompResolvePerAxisBlit, ShaderType::COMPUTE}}
        );
        IRRender::createNamedResource<Buffer>(
            "SunShadowDepthMap",
            nullptr,
            IRPrefab::SunShadow::kSourceFaceDefaultLayout.bufferBytes(),
            BUFFER_STORAGE_DYNAMIC,
            BufferTarget::SHADER_STORAGE,
            kBufferIndex_SunShadowDepthMap
        );

        SystemId systemId = registerSystem<
            BAKE_SUN_SHADOW_MAP,
            C_TriangleCanvasTextures,
            C_CanvasSunShadow,
            C_TrixelCanvasRenderBehavior>("BakeSunShadowMap");
        auto *p = getSystemParams<System<BAKE_SUN_SHADOW_MAP>>(systemId);
        p->analyticCasterFrameBuf_ = IRRender::createNamedResource<Buffer>(
                                         "AnalyticCasterFrameBuffer",
                                         nullptr,
                                         sizeof(FrameDataVoxelToCanvas),
                                         BUFFER_STORAGE_DYNAMIC
        )
                                         .second;
        p->boxSunProgram_ =
            IRRender::createNamedResource<ShaderProgram>(
                "BoxSunShadowProgram",
                std::vector{ShaderStage{IRRender::kFileCompBakeBoxSunShadow, ShaderType::COMPUTE}}
            ).second;
        p->hierarchyProgram_ =
            IRRender::createNamedResource<ShaderProgram>(
                "SunHierarchyProgram",
                std::vector{ShaderStage{IRRender::kFileCompBuildSunHierarchy, ShaderType::COMPUTE}}
            ).second;
        auto hierarchyFrame = [](const std::string &name, ivec4 params) {
            return IRRender::createNamedResource<Buffer>(
                       name,
                       &params,
                       sizeof(params),
                       BUFFER_STORAGE_DYNAMIC,
                       BufferTarget::UNIFORM,
                       kBufferIndex_RevoxelizeDetachedParams
            )
                .second;
        };
        for (int ordered = 0; ordered < 2; ++ordered) {
            for (int pass = 0; pass < IRPrefab::SunShadow::kSourceFaceHierarchyMaxBuildPasses;
                 ++pass) {
                p->hierarchyFrames_[ordered][pass] = hierarchyFrame(
                    "SunHierarchyFrameBuffer" + std::to_string(ordered) + std::to_string(pass),
                    ivec4(pass, ordered, 0, 0)
                );
            }
        }
        const std::array<int, 3> orderPasses{
            IRPrefab::SunShadow::kSourceFaceHierarchyOrderCount,
            IRPrefab::SunShadow::kSourceFaceHierarchyOrderScan,
            IRPrefab::SunShadow::kSourceFaceHierarchyOrderScatter
        };
        for (std::size_t i = 0; i < orderPasses.size(); ++i) {
            p->hierarchyOrderFrames_[i] = hierarchyFrame(
                "SunHierarchyOrderFrameBuffer" + std::to_string(orderPasses[i]),
                ivec4(0, 0, orderPasses[i], 0)
            );
        }
        p->voxelFaceProgram_ =
            IRRender::createNamedResource<ShaderProgram>(
                "VoxelSunFacesProgram",
                std::vector{ShaderStage{IRRender::kFileCompBakeVoxelSunFaces, ShaderType::COMPUTE}}
            ).second;
        p->voxelFaceFrameBuf_ = IRRender::createNamedResource<Buffer>(
                                    "VoxelSunFaceFrameBuffer",
                                    nullptr,
                                    sizeof(VoxelSunFaceFrame),
                                    BUFFER_STORAGE_DYNAMIC,
                                    BufferTarget::UNIFORM,
                                    kBufferIndex_RevoxelizeDetachedParams
        )
                                    .second;
        p->voxelFacePassFrames_.reserve(8);
        p->voxelFaceAdmissionScratch_ = IRRender::createNamedResource<Buffer>(
                                            "VoxelSunFaceAdmissionScratch",
                                            nullptr,
                                            2 * sizeof(std::uint32_t),
                                            BUFFER_STORAGE_DYNAMIC
        )
                                            .second;
        p->detachedShadowFrameBuf_ = IRRender::createNamedResource<Buffer>(
                                         "DetachedShadowFrameBuffer",
                                         nullptr,
                                         sizeof(DetachedShadowFrame),
                                         BUFFER_STORAGE_DYNAMIC,
                                         BufferTarget::UNIFORM,
                                         kBufferIndex_RevoxelizeDetachedParams
        )
                                         .second;
        p->fogObserverBuf_ = IRRender::createNamedResource<Buffer>(
                                 "SunShadowFogObservers",
                                 nullptr,
                                 sizeof(FrameDataFogObservers),
                                 BUFFER_STORAGE_DYNAMIC,
                                 BufferTarget::UNIFORM,
                                 kBufferIndex_FogObservers
        )
                                 .second;
        p->fogWindowPlaceholder_ =
            IRRender::getNamedResource<Texture2D>("FogCullVisiblePlaceholder");
        p->fogWindow_ = p->fogWindowPlaceholder_;
        p->revoxelizeParamsBuf_ =
            IRRender::getNamedResource<Buffer>("RevoxelizeDetachedParamsBuffer");
        p->clearProgram_ = IRRender::getNamedResource<ShaderProgram>("ClearSunShadowMapProgram");
        p->bakeProgram_ = IRRender::getNamedResource<ShaderProgram>("BakeSunShadowMapProgram");
        if constexpr (
            IRPrefab::SunShadow::kSunDepthSlabSlots > 0u &&
            !IRPrefab::SunShadow::kSunDepthSlabDirectMapped
        ) {
            p->bakeCooperativeProgram_ = IRRender::createNamedResource<ShaderProgram>(
                                             "BakeSunShadowMapCooperativeProgram",
                                             std::vector{ShaderStage{
                                                 IRRender::kFileCompBakeSunShadowMapCooperative,
                                                 ShaderType::COMPUTE
                                             }}
            ).second;
        }
        p->worldPlacedScatterProgram_ =
            IRRender::getNamedResource<ShaderProgram>("ResolveWorldPlacedDepthProgram");
        p->worldPlacedBlitProgram_ =
            IRRender::getNamedResource<ShaderProgram>("WorldPlacedDepthBlitProgram");
        p->worldPlacedCasters_.reserve(8);
        p->sunShadowDepthMap_ = IRRender::getNamedResource<Buffer>("SunShadowDepthMap");
        p->writeRecordCapacityWord();
        p->voxelFrameDataBuf_ = IRRender::getNamedResource<Buffer>("SingleVoxelFrameData");
        IRRender::tagGpuStage(systemId, "bakeSunShadowMap");
        return systemId;
    }
};

// Read-back accessor mirroring lightGatherRecords's pattern
// (system_compute_light_volume.hpp). The culling minimap's caster domain
// reads this frame's world-placed casters back rather than re-running
// gatherWorldPlacedCasters() itself.
inline const std::vector<WorldPlacedCaster> &worldPlacedCasters(SystemId bakeSunShadowMapSystem) {
    return getSystemParams<System<BAKE_SUN_SHADOW_MAP>>(bakeSunShadowMapSystem)
        ->worldPlacedCasters_;
}

} // namespace IRSystem

#endif /* SYSTEM_BAKE_SUN_SHADOW_MAP_H */
