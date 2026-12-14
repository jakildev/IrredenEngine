#ifndef SYSTEM_SHAPES_TO_TRIXEL_H
#define SYSTEM_SHAPES_TO_TRIXEL_H

#include <irreden/ir_render.hpp>
#include <irreden/render/shader.hpp>
#include <irreden/render/shader_names.hpp>
#include <irreden/render/canvas_coverage.hpp>
#include <irreden/ir_entity.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_constants.hpp>
#include <irreden/math/sdf.hpp>

#include <irreden/voxel/components/component_shape_descriptor.hpp>
#include <irreden/common/components/component_world_transform.hpp>
#include <irreden/render/canvas_clear.hpp>
#include <irreden/render/components/component_entity_canvas.hpp>
#include <irreden/render/components/component_triangle_canvas_textures.hpp>
#include <irreden/voxel/components/component_voxel_pool.hpp>
#include <irreden/render/cull_viewport_state.hpp>
#include <irreden/render/lod_tier_snapshot.hpp>
#include <irreden/render/lod_utils.hpp>
#include <irreden/render/sun_shadow_constants.hpp>
#include <irreden/render/systems/system_bake_sun_shadow_map.hpp>
#include <irreden/render/systems/system_fog_reveal_eval_shape.hpp>
#include <irreden/render/camera.hpp>
#include <irreden/render/shape_tile_domain.hpp>
#include <irreden/render/voxel_dispatch_grid.hpp>

#include <irreden/render/gpu_stage_timing.hpp>
#include <irreden/render/gpu_substage_timing.hpp>
#include <irreden/ir_profile.hpp>

#include <algorithm>
#include <cstring>
#include <limits>
#include <optional>
#include <unordered_map>
#include <vector>

using namespace IRComponents;
using namespace IRMath;
using namespace IRRender;

namespace IRSystem {

constexpr int kMaxShapeDescriptors = 8192;
constexpr int kMaxShapeTileDescriptors = 262144;
constexpr int kShapeTileSize = 8;
// Bit 31 of an owner word marks an occluded x-ray candidate (the shader's
// kXrayCandidateBit), so every sample owner key keeps it clear.
constexpr std::uint32_t kShapeXrayCandidateBit = 0x80000000u;
constexpr std::uint32_t kShapeSampleOwnerEmpty = std::numeric_limits<std::uint32_t>::max();
constexpr std::uint64_t kShapeSampleOwnerKeyCount =
    std::uint64_t(kMaxShapeTileDescriptors) * kShapeTileSize * kShapeTileSize * 6;
static_assert(
    kShapeSampleOwnerKeyCount <= kShapeXrayCandidateBit,
    "Shape sample owner keys must leave bit 31 free for x-ray candidates"
);
static_assert(
    ((kShapeSampleOwnerKeyCount - 1) | kShapeXrayCandidateBit) < kShapeSampleOwnerEmpty,
    "The largest x-ray candidate key must stay below the empty owner sentinel"
);

template <> struct System<SHAPES_TO_TRIXEL> {
    using CanvasId = IREntity::EntityId;
    using GhostEval = System<FOG_REVEAL_EVAL_SHAPE_GHOST>;

    ShaderProgram *shapeDepthProgram_ = nullptr;
    ShaderProgram *shapePublishProgram_ = nullptr;
    ShaderProgram *shapeCasterProgram_ = nullptr;
    ShaderProgram *shapeOwnerProgram_ = nullptr;
    Buffer *shapesFrameDataBuf_ = nullptr;
    GPUShapesFrameData frameData_{};
    Buffer *animationParamsBuf_ = nullptr;

    std::unordered_map<CanvasId, std::vector<GPUShapeDescriptor>> gpuShapesByCanvas_;
    // Owner translation per entity canvas, snapshotted at beginTick. An entity
    // canvas rasters in its owner's model frame and the composite places the
    // whole canvas at the owner's yawed iso position, so a shape targeting one
    // is positioned by its offset from the owner, never by its world position.
    std::unordered_map<CanvasId, vec3> entityCanvasOrigins_;
    std::optional<IsoBounds2D> cullBounds_;
    // Camera Z-yaw snapshotted at beginTick so the cull pass and the
    // per-tile dispatch share byte-identical values even if a script
    // mutates yaw mid-frame. visualYaw_ is split via computeYawSplit
    // into rasterYaw_ (cardinal multiple of pi/2) + residualYaw_; the
    // shapes shader rasterizes at rasterYaw_ so its output aligns with
    // the voxel pool's cardinal-snap raster, and yawCos_/yawSin_ are
    // the cos/sin of rasterYaw_ (always exact ±1 / 0). yawZero_ is
    // the rasterYaw==0 fast path; it stays true for visualYaw inside
    // (-pi/4, +pi/4) where rasterYaw rounds to 0. residualYaw_ is
    // mirrored into the UBO for shaders downstream of this pass; the
    // CPU side of this system does not consume it.
    float visualYaw_ = 0.0f;
    float rasterYaw_ = 0.0f;
    float residualYaw_ = 0.0f;
    float yawCos_ = 1.0f;
    float yawSin_ = 0.0f;
    // Cardinal snap index of rasterYaw_, reused by the cull-pass view rotation
    // (IRMath::rotateCardinalZ) so it shares the rasterizer's world->view
    // permutation instead of open-coding the same cos/sin product.
    IRMath::CardinalIndex cardinalIndex_ = IRMath::CardinalIndex::k0;
    bool yawZero_ = true;
    // Continuous-yaw snapshot for the smooth camera Z-yaw SDF path.
    // smoothYaw_ is true inside a residual bracket (residualYaw != 0); the cull
    // (any canvas — widening is conservative) and the main-canvas tile footprint
    // then project at the full visualYaw and grow by the continuous |cos|,|sin|
    // (up to the sqrt(2) footprint at +/-45deg) so off-center shapes inside the
    // rotated footprint are not dropped from the cardinal-snapped viewport.
    // yawCosVisual_/yawSinVisual_ are cos/sin(visualYaw_).
    bool smoothYaw_ = false;
    vec4 cameraViewRotation_ = vec4(0.0f);
    float yawCosVisual_ = 1.0f;
    float yawSinVisual_ = 0.0f;
    // Tier state captured at beginTick: the active tier LOD_UPDATE wrote in the
    // UPDATE phase plus every pinned entity. The per-entity tick skips shapes
    // whose [lodMax_ .. lodMin_] band does not contain their resolved tier.
    IRPrefab::Lod::TierSnapshot lod_;
    const std::vector<GhostEval::HeldPose> *heldGhostPoses_ = nullptr;

    void tick(
        IREntity::EntityId entityId, const C_ShapeDescriptor &shape, const C_WorldTransform &xform
    ) {
        if ((shape.flags_ & SHAPE_FLAG_VISIBLE) == 0u ||
            (shape.flags_ & SHAPE_FLAG_FOG_HIDDEN) != 0u) {
            return;
        }
        const C_WorldTransform *pose = &xform;
        if ((shape.flags_ & IRMath::SDF::SHAPE_FLAG_FOG_GHOST) != 0u) {
            const auto &held = *heldGhostPoses_;
            const auto it = std::lower_bound(
                held.begin(),
                held.end(),
                entityId,
                [](const auto &entry, IREntity::EntityId id) { return entry.entity_ < id; }
            );
            if (it != held.end() && it->entity_ == entityId) {
                pose = &it->pose_;
            }
        }
        if (IRRender::shouldSkipAtLod(shape.lodMin_, shape.lodMax_, lod_.resolve(entityId))) {
            return;
        }
        if (cullBounds_.has_value()) {
            vec3 sizeForExtent = vec3(shape.params_);
            const bool hasRotation = IRMath::abs(pose->rotation_.w) < 0.9999f;
            if (hasRotation) {
                vec3 ax = IRMath::abs(
                    IRMath::rotateVectorByQuat(vec3(sizeForExtent.x, 0, 0), pose->rotation_)
                );
                vec3 ay = IRMath::abs(
                    IRMath::rotateVectorByQuat(vec3(0, sizeForExtent.y, 0), pose->rotation_)
                );
                vec3 az = IRMath::abs(
                    IRMath::rotateVectorByQuat(vec3(0, 0, sizeForExtent.z), pose->rotation_)
                );
                sizeForExtent = ax + ay + az;
            }
            vec2 shapeIsoPosition;
            if (IRMath::dot(cameraViewRotation_, cameraViewRotation_) > 0.5f) {
                const auto inverse = IRMath::quatInverse(cameraViewRotation_);
                sizeForExtent =
                    IRMath::abs(IRMath::rotateVectorByQuat(vec3(sizeForExtent.x, 0, 0), inverse)) +
                    IRMath::abs(IRMath::rotateVectorByQuat(vec3(0, sizeForExtent.y, 0), inverse)) +
                    IRMath::abs(IRMath::rotateVectorByQuat(vec3(0, 0, sizeForExtent.z), inverse));
                shapeIsoPosition = IRMath::pos3DtoPos2DIso(
                    IRMath::rotateVectorByQuat(pose->translation_, inverse)
                );
            } else if (smoothYaw_) {
                // Continuous-yaw cull: project the center at the full visualYaw
                // and grow the iso half-extent by the continuous |c|,|s| (up to
                // the sqrt(2) footprint at +/-45deg) so off-center shapes inside
                // the rotated footprint survive the cardinal-snapped viewport.
                sizeForExtent =
                    IRMath::yawGrownIsoHalfExtent(sizeForExtent, yawCosVisual_, yawSinVisual_);
                shapeIsoPosition = IRMath::pos3DtoPos2DIsoYawed(pose->translation_, visualYaw_);
            } else {
                vec3 viewPos = pose->translation_;
                if (!yawZero_) {
                    viewPos = IRMath::rotateCardinalZ(pose->translation_, cardinalIndex_);
                    sizeForExtent = IRMath::yawGrownIsoHalfExtent(sizeForExtent, yawCos_, yawSin_);
                }
                shapeIsoPosition = IRMath::pos3DtoPos2DIso(viewPos);
            }
            vec2 shapeIsoHalfExtent = IRMath::shapeIsoHalfExtent(sizeForExtent);
            if (shapeIsoPosition.x + shapeIsoHalfExtent.x < cullBounds_->min_.x ||
                shapeIsoPosition.x - shapeIsoHalfExtent.x > cullBounds_->max_.x ||
                shapeIsoPosition.y + shapeIsoHalfExtent.y < cullBounds_->min_.y ||
                shapeIsoPosition.y - shapeIsoHalfExtent.y > cullBounds_->max_.y) {
                return;
            }
        }

        CanvasId canvas = shape.canvasEntity_;
        if (canvas == IREntity::kNullEntity) {
            canvas = IRRender::getActiveCanvasEntity();
        }

        auto &bucket = gpuShapesByCanvas_[canvas];
        if (static_cast<int>(bucket.size()) >= kMaxShapeDescriptors) {
            return;
        }
        GPUShapeDescriptor desc{};
        desc.worldPosition = vec4(pose->translation_, 1.0f);
        if (auto origin = entityCanvasOrigins_.find(canvas); origin != entityCanvasOrigins_.end()) {
            desc.worldPosition = vec4(pose->translation_ - origin->second, 1.0f);
        }
        desc.params = shape.params_;
        desc.rotation = pose->rotation_;
        desc.shapeType = static_cast<std::uint32_t>(shape.shapeType_);
        desc.color = shape.color_.toPackedRGBA();
        desc.entityId = entityId;
        desc.jointIndex = 0;
        desc.flags = (shape.flags_ & ~IRMath::SDF::kShapeFogBodyFactorMask) |
                     (static_cast<std::uint32_t>(shape.fogBodyFactor_)
                      << IRMath::SDF::kShapeFogBodyFactorShift);
        desc.lodLevel = IRRender::toUnderlying(shape.lodMin_);
        bucket.push_back(desc);
    }

    void beginTick() {
        heldGhostPoses_ = &IRPrefab::Fog::heldShapeGhostPoses();
        IRPrefab::CanvasCoverage::syncMainBacking();
        const auto bakeSystem = findSystem(BAKE_SUN_SHADOW_MAP);
        if (bakeSystem != kNullSystemId) {
            auto *baker = getSystemParams<System<BAKE_SUN_SHADOW_MAP>>(bakeSystem);
            baker->beginVoxelFaceCoverage();
        }
        gpuShapesByCanvas_.clear();
        executeQuery<C_TriangleCanvasTextures>([](C_TriangleCanvasTextures &textures) {
            textures.shapeGeometry_.reset();
        });

        // Dense per-archetype-column scan of the canvas owners (a handful of
        // entities), never a per-shape getComponent.
        entityCanvasOrigins_.clear();
        for (IREntity::ArchetypeNode *node : IREntity::queryArchetypeNodesSimple(
                 IREntity::getArchetype<C_EntityCanvas, C_WorldTransform>()
             )) {
            const std::vector<C_EntityCanvas> &canvases =
                IREntity::getComponentData<C_EntityCanvas>(node);
            const std::vector<C_WorldTransform> &transforms =
                IREntity::getComponentData<C_WorldTransform>(node);
            for (int i = 0; i < node->length_; ++i) {
                if (canvases[i].canvasEntity_ != IREntity::kNullEntity) {
                    entityCanvasOrigins_[canvases[i].canvasEntity_] = transforms[i].translation_;
                }
            }
        }

        lod_.capture();

        // Snapshot camera yaw once for the whole tick so the cull
        // pass and the per-tile dispatch share the same value, even
        // if a script mutates yaw mid-frame. The shape SDF
        // rasterizes at rasterYaw (cardinal-snap) so it lines up
        // trixel-for-trixel with the voxel pool's cardinal-snap
        // raster; the screen-space residual rotate pass
        // handles the leftover residualYaw on screen.
        visualYaw_ = IRPrefab::Camera::getYaw();
        const auto [rasterYaw, residualYaw] = IRPrefab::Camera::computeYawSplit(visualYaw_);
        rasterYaw_ = rasterYaw;
        residualYaw_ = residualYaw;
        cardinalIndex_ = IRMath::rasterYawCardinalIndex(rasterYaw);
        const vec2 cardinalCosSin = IRMath::cardinalYawCosSin(cardinalIndex_);
        yawCos_ = cardinalCosSin.x;
        yawSin_ = cardinalCosSin.y;
        yawZero_ = (rasterYaw_ == 0.0f);
        // Smooth camera Z-yaw: continuous-yaw cull/footprint inside a
        // residual bracket. cos/sin of the full visualYaw (not the cardinal
        // table) so the rotated footprint grows to the true sqrt(2) extent.
        cameraViewRotation_ =
            IRRender::isSpatialViewEnabled() ? IRRender::getViewRotation() : vec4(0.0f);
        smoothYaw_ = IRRender::isSpatialViewEnabled() || (residualYaw_ != 0.0f);
        yawCosVisual_ = IRMath::cos(visualYaw_);
        yawSinVisual_ = IRMath::sin(visualYaw_);

        IREntity::EntityId mainCanvas = IRRender::getActiveCanvasEntity();
        auto texOpt = IREntity::getComponentOptional<C_TriangleCanvasTextures>(mainCanvas);
        if (texOpt.has_value()) {
            C_CullViewport &cull = IRRender::cullViewportSingleton();
            IRRender::updateCullViewport(
                cull,
                IRRender::getEffectiveCameraIso(),
                IRRender::getCameraZoom(),
                IRPrefab::CanvasCoverage::logicalSize(mainCanvas, texOpt.value()->size_)
            );
            constexpr int kMargin = 4;
            // Widen to the shadow-feeder AABB (visible ∪ swept along
            // -sunDir by kSunShadowMaxDistance) so off-screen SDF
            // casters still write distances into trixelDistances and
            // feed BAKE_SUN_SHADOW_MAP. The same widened bounds are
            // uploaded as cullIsoMin/Max in endTick so per-tile
            // shaders never clip a shadow-feeder pixel. Sun-direction
            // resolution is gated on the shadow flag so a disabled-
            // shadow creation skips the C_LightSource archetype scan.
            const auto shadowFeeder = IRPrefab::SunShadow::frameShadowFeederParams();
            cullBounds_ = IRPrefab::SunShadow::shadowFeederCullViewport(
                kMargin,
                shadowFeeder,
                cull.viewport_
            );
        } else {
            cullBounds_.reset();
        }
    }

    void endTick() {
        IR_PROFILE_SCOPE("shapeEncode");
        IREntity::EntityId mainCanvas = IRRender::getActiveCanvasEntity();
        const float visualYaw = visualYaw_;
        const float rasterYaw = rasterYaw_;
        const float residualYaw = residualYaw_;

        for (auto &[canvasId, gpuShapes] : gpuShapesByCanvas_) {
            if (gpuShapes.empty()) {
                continue;
            }

            auto texturesOpt = IREntity::getComponentOptional<C_TriangleCanvasTextures>(canvasId);
            if (!texturesOpt.has_value()) {
                continue;
            }
            auto &canvasTextures = *texturesOpt.value();

            const bool entityCanvas = entityCanvasOrigins_.contains(canvasId);
            const auto shadow = IREntity::getComponentOptional<C_CanvasSunShadow>(canvasId);
            const auto behavior =
                IREntity::getComponentOptional<C_TrixelCanvasRenderBehavior>(canvasId);
            System<BAKE_SUN_SHADOW_MAP> *baker = nullptr;
            if (shadow.has_value() && behavior.has_value() &&
                behavior.value()->useCameraPositionIso_) {
                const auto bakeSystem = findSystem(BAKE_SUN_SHADOW_MAP);
                if (bakeSystem != kNullSystemId) {
                    baker = getSystemParams<System<BAKE_SUN_SHADOW_MAP>>(bakeSystem);
                }
            }
            if (canvasId == mainCanvas) {
                frameData_.cameraTrixelOffset = IRRender::getEffectiveCameraIso();
            } else if (entityCanvas) {
                // The owner's model frame: no camera term (the composite places
                // the canvas), and the voxel raster's color, depth and ids are
                // kept — VOXEL_TO_TRIXEL_STAGE_1 cleared this canvas when it
                // rastered a pool into it this frame (renderedSubdivisions_ > 0),
                // so this pass must run after it. A shape-only canvas is reset
                // here through the same sentinel + Metal scratch mirror.
                frameData_.cameraTrixelOffset = vec2(0.0f);
                if (canvasTextures.renderedSubdivisions_ == 0) {
                    clearCanvasAndDistances(canvasId, canvasTextures);
                }
            } else {
                clearCanvasAndDistances(canvasId, canvasTextures);
                vec3 entityPos = vec3(gpuShapes[0].worldPosition);
                frameData_.cameraTrixelOffset = -pos3DtoPos2DIso(entityPos);
            }
            frameData_.trixelCanvasOffsetZ1 = IRMath::trixelOriginOffsetZ1(canvasTextures.size_);
            frameData_.canvasSize = canvasTextures.size_;
            frameData_.shapeCount = static_cast<int>(gpuShapes.size());
            const auto renderMode = IRRender::getSubdivisionMode();
            // An entity canvas rasters at the density its voxel producer stored
            // and the composite divides out (renderedSubdivisions_, capped by the
            // canvas footprint); the global effective subdivision would scale
            // the shape and its offset by the cap ratio.
            const int effectiveSub = entityCanvas
                                         ? IRMath::max(canvasTextures.renderedSubdivisions_, 1)
                                         : IRRender::getVoxelRenderEffectiveSubdivisions();
            frameData_.voxelRenderOptions = ivec2(static_cast<int>(renderMode), effectiveSub);
            if (cullBounds_.has_value() && canvasId == mainCanvas) {
                frameData_.cullIsoMin = ivec2(IRMath::floor(cullBounds_->min_));
                frameData_.cullIsoMax = ivec2(IRMath::ceil(cullBounds_->max_));
            } else {
                frameData_.cullIsoMin = ivec2(-999999);
                frameData_.cullIsoMax = ivec2(999999);
            }
            frameData_.visualYaw = visualYaw;
            frameData_.rasterYaw = rasterYaw;
            frameData_.residualYaw = residualYaw;
            // Smooth camera Z-yaw: the continuous-yaw SDF path runs on the
            // rotating main world canvas and on entity canvases, whose content
            // is camera-composed (the composite applies no rotation, so the
            // owner-relative offset must be projected at the full visual yaw,
            // like the composite projects the owner). Other canvases keep the
            // cardinal rasterYaw + faceDeform path.
            const bool canvasSmoothYaw = smoothYaw_ && (canvasId == mainCanvas || entityCanvas);
            frameData_.smoothYawEnabled = canvasSmoothYaw ? 1 : 0;
            frameData_.cameraViewRotation =
                (canvasId == mainCanvas || entityCanvas) ? cameraViewRotation_ : vec4(0.0f);
            frameData_.latticeShapes = entityCanvas && !IRRender::isSpatialViewEnabled() ? 1 : 0;
            // Residual yaw is folded into faceDeform per-face for the shapes
            // shader. Identity at residualYaw == 0.
            const mat2 fdX = IRMath::faceDeformationMatrix(IRMath::kXFace, residualYaw);
            const mat2 fdY = IRMath::faceDeformationMatrix(IRMath::kYFace, residualYaw);
            const mat2 fdZ = IRMath::faceDeformationMatrix(IRMath::kZFace, residualYaw);
            frameData_.faceDeform[IRMath::kXFace] = vec4(fdX[0], fdX[1]);
            frameData_.faceDeform[IRMath::kYFace] = vec4(fdY[0], fdY[1]);
            frameData_.faceDeform[IRMath::kZFace] = vec4(fdZ[0], fdZ[1]);

            if (entityCanvas) {
                // The voxel raster stores a revoxelized canvas's cells at
                // rounded lattice positions and the composite places the whole
                // canvas at the owner plus the half-cell phase
                // (renderedCellOffset_, view-local), so every displayed cell
                // sits at integer + phase. A shape rastered into the canvas
                // snaps to that same lattice: its owner offset loses the phase
                // (rotated into the world frame the offset is projected in),
                // the shader's per-axis rounding lands it on a lattice cell,
                // and the composite's phase puts the cell back where the voxels
                // are. Shifting the raster by the phase's iso projection
                // instead keeps the centroid but breaks the trixel parity the
                // local-triangle gather reads, so the shape's hexagons come out
                // as bow ties. Zero on a plain DETACHED or shape-only canvas.
                const vec3 phase = canvasTextures.renderedCellOffset_;
                const vec4 worldPhase =
                    IRMath::dot(cameraViewRotation_, cameraViewRotation_) > 0.5f
                        ? vec4(IRMath::rotateVectorByQuat(phase, cameraViewRotation_), 0.0f)
                        : vec4(
                              yawCosVisual_ * phase.x - yawSinVisual_ * phase.y,
                              yawSinVisual_ * phase.x + yawCosVisual_ * phase.y,
                              phase.z,
                              0.0f
                          );
                for (GPUShapeDescriptor &shape : gpuShapes) {
                    shape.worldPosition -= worldPhase;
                }
            }

            int gridX = 1;
            const int tileCount = buildAndUploadTileDescriptors(
                gpuShapes,
                canvasTextures.shapeGeometry_,
                effectiveSub,
                renderMode,
                ShapeTileYaw{
                    rasterYaw,
                    yawCos_,
                    yawSin_,
                    canvasSmoothYaw,
                    visualYaw,
                    yawCosVisual_,
                    yawSinVisual_,
                    frameData_.cameraViewRotation
                },
                frameData_.latticeShapes != 0,
                shapeCanvasReachableIso(
                    frameData_.trixelCanvasOffsetZ1,
                    frameData_.cameraTrixelOffset,
                    renderMode == SubdivisionMode::NONE ? 1 : effectiveSub,
                    frameData_.canvasSize
                ),
                gridX
            );
            if (tileCount == 0) {
                continue;
            }
            const bool hasXray = std::any_of(
                gpuShapes.begin(),
                gpuShapes.end(),
                [](const GPUShapeDescriptor &shape) {
                    return (shape.flags & SHAPE_FLAG_XRAY_OCCLUDED) != 0;
                }
            );
            const bool pairedCardinalShapeDepth = baker != nullptr &&
                                                  baker->beginVoxelFaceCoverage() &&
                                                  canvasId == mainCanvas && !hasXray;
            frameData_.finiteCoverage = pairedCardinalShapeDepth ? 1 : 0;
            const int gridY = IRMath::divCeil(tileCount, gridX);
            frameData_.tileGridX = gridX;
            canvasTextures.shapeGeometry_.upload(gpuShapes, frameData_);
            Buffer *shapeDescriptors = canvasTextures.shapeGeometry_.descriptors_.second;

            {
                IRRender::GpuSubStageScope timing("shapeOwnerClear");
                canvasTextures.shapeGeometry_.prepareSampleOwners(canvasTextures.size_);
                // Shapes borrow the animation slot until their dispatches complete.
                canvasTextures.shapeGeometry_.sampleOwners_.second->bindBase(
                    BufferTarget::SHADER_STORAGE,
                    kBufferIndex_ShapeSampleOwners
                );
            }
            canvasTextures.shapeGeometry_.tiles_.second->bindBase(
                BufferTarget::SHADER_STORAGE,
                kBufferIndex_ShapeTileDescriptors
            );
            shapeDepthProgram_->use();
            shapeDescriptors->bindBase(BufferTarget::SHADER_STORAGE, kBufferIndex_ShapeDescriptors);
            canvasTextures.bindDistancesForWrite(
                1,
                TextureAccess::READ_WRITE,
                CanvasDistanceContent::QUERIED
            );
            // All three declared kernel slots are bound ahead of BOTH passes,
            // even though pass 0 reads only distances: Metal validates every
            // argument a kernel declares at each dispatch, and unit 0 still
            // holds an R32I distance texture from an earlier pass, so leaving
            // colors unbound for pass 0 aborts on a type mismatch under
            // `MTL_DEBUG_LAYER=1`. Colors is READ_WRITE (not WRITE_ONLY) so the
            // publish pass's SHAPE_FLAG_XRAY_OCCLUDED branch can load the
            // existing canvas color and blend the elected occluded sample on
            // top at reduced alpha; every other write is a pure store.
            canvasTextures.getTextureColors()
                ->bindAsImage(0, TextureAccess::READ_WRITE, TextureFormat::RGBA8);
            canvasTextures.getTextureEntityIds()
                ->bindAsImage(2, TextureAccess::WRITE_ONLY, TextureFormat::RG32UI);

            shapesFrameDataBuf_->bindBase(BufferTarget::UNIFORM, kBufferIndex_ShapesFrameData);

            // Pass 0: depth via imageAtomicMin
            {
                IRRender::GpuSubStageScope timing("shapeDepth");
                shapesFrameDataBuf_->subData(0, sizeof(GPUShapesFrameData), &frameData_);

                IRRender::device()->dispatchCompute(
                    static_cast<std::uint32_t>(gridX),
                    static_cast<std::uint32_t>(gridY),
                    1
                );
                IRRender::device()->memoryBarrier(BarrierType::SHADER_IMAGE_ACCESS);
            }

            {
                IRRender::GpuSubStageScope timing("shapeOwnerElect");
                shapeOwnerProgram_->use();
                IRRender::device()->dispatchCompute(
                    static_cast<std::uint32_t>(gridX),
                    static_cast<std::uint32_t>(gridY),
                    1
                );
                IRRender::device()->memoryBarrier(BarrierType::SHADER_STORAGE);
            }

            // Pass 1: color + entity ID from the elected depth winner. A pixel
            // no sample owns takes one blend instead, from the occluded x-ray
            // sample the owner pass elected for it, so every pixel has at most
            // one writer in this dispatch.
            canvasTextures.getTextureColors()
                ->bindAsImage(0, TextureAccess::READ_WRITE, TextureFormat::RGBA8);
            canvasTextures.getTextureEntityIds()
                ->bindAsImage(2, TextureAccess::WRITE_ONLY, TextureFormat::RG32UI);

            {
                IRRender::GpuSubStageScope timing("shapePublish");
                shapePublishProgram_->use();

                IRRender::device()->dispatchCompute(
                    static_cast<std::uint32_t>(gridX),
                    static_cast<std::uint32_t>(gridY),
                    1
                );
                IRRender::device()->memoryBarrier(BarrierType::SHADER_IMAGE_ACCESS);
            }

            canvasTextures.shapeGeometry_.publishSamples(
                !hasXray,
                IRSystem::getEventTickCount(IRTime::RENDER)
            );

            if (baker != nullptr) {
                {
                    IRRender::GpuSubStageScope timing("shapeCastBoxes");
                    // The box bake centers each caster where this canvas drew it.
                    shapesFrameDataBuf_->bindBase(
                        BufferTarget::UNIFORM,
                        kBufferIndex_ShapesFrameData
                    );
                    baker->bakeAnalyticBoxes(
                        static_cast<int>(gpuShapes.size()),
                        renderMode == SubdivisionMode::NONE ? 1 : effectiveSub
                    );
                }
                const bool hasNonBoxCasters = std::any_of(
                    gpuShapes.begin(),
                    gpuShapes.end(),
                    [](const GPUShapeDescriptor &shape) {
                        return shape.shapeType !=
                               static_cast<std::uint32_t>(IRMath::SDF::ShapeType::BOX);
                    }
                );
                Texture2D *casterDepth = nullptr;
                if (hasNonBoxCasters) {
                    IRRender::GpuSubStageScope timing("shapeCastClear");
                    casterDepth = baker->prepareAnalyticCasterDepth(frameData_);
                }
                if (casterDepth) {
                    shapeCasterProgram_->use();
                    // Non-box analytic casters retain their separate depth input.
                    casterDepth->bindAsImage(1, TextureAccess::READ_WRITE, TextureFormat::R32I);
                    {
                        IRRender::GpuSubStageScope timing("shapeCastFallback");
                        shapesFrameDataBuf_->bindBase(
                            BufferTarget::UNIFORM,
                            kBufferIndex_ShapesFrameData
                        );
                        IRRender::device()->dispatchCompute(
                            static_cast<std::uint32_t>(gridX),
                            static_cast<std::uint32_t>(gridY),
                            1
                        );
                        IRRender::device()->memoryBarrier(BarrierType::SHADER_IMAGE_ACCESS);
                    }
                    {
                        IRRender::GpuSubStageScope timing("shapeCastResolve");
                        IRRender::device()->resolveImageAtomicScratch(casterDepth);
                    }
                    {
                        IRRender::GpuSubStageScope timing("shapeCastBake");
                        baker->bakeAnalyticCasterDepth(canvasTextures.getTextureEntityIds());
                    }
                    canvasTextures.getTextureColors()
                        ->bindAsImage(0, TextureAccess::READ_WRITE, TextureFormat::RGBA8);
                    canvasTextures.bindDistancesForWrite(
                        1,
                        TextureAccess::READ_WRITE,
                        CanvasDistanceContent::QUERIED
                    );
                }
            }

            animationParamsBuf_->bindBase(
                BufferTarget::SHADER_STORAGE,
                kBufferIndex_AnimationParams
            );
            auto &timing = IRRender::gpuStageTiming();
            timing.visibleShapeCount_ = static_cast<std::uint32_t>(gpuShapes.size());
            timing.shapeGroupsZ_ = 0;
        }
    }

    static SystemId create() {
        IRRender::ensureCullViewportSingleton();
        IRRender::createNamedResource<ShaderProgram>(
            "ShapesToTrixelDepthProgram",
            std::vector{ShaderStage{IRRender::kFileCompShapesToTrixelDepth, ShaderType::COMPUTE}}
        );
        IRRender::createNamedResource<ShaderProgram>(
            "ShapesToTrixelPublishProgram",
            std::vector{ShaderStage{IRRender::kFileCompShapesToTrixelPublish, ShaderType::COMPUTE}}
        );
        IRRender::createNamedResource<ShaderProgram>(
            "ShapesToTrixelCasterProgram",
            std::vector{ShaderStage{IRRender::kFileCompShapesToTrixelCaster, ShaderType::COMPUTE}}
        );
        IRRender::createNamedResource<ShaderProgram>(
            "ShapesToTrixelOwnerProgram",
            std::vector{ShaderStage{IRRender::kFileCompShapesToTrixelOwner, ShaderType::COMPUTE}}
        );
        IRRender::createNamedResource<Buffer>(
            "ShapesFrameDataBuffer",
            nullptr,
            sizeof(GPUShapesFrameData),
            BUFFER_STORAGE_DYNAMIC,
            BufferTarget::UNIFORM,
            kBufferIndex_ShapesFrameData
        );
        // Binding 21 mirrors c_shapes_to_trixel_body.glsl's declared jointData[];
        // shapes currently leave jointIndex at 0. It is not used by the voxel
        // skinning path (which uses EntityTransformBuffer at binding 18 and
        // per-voxel bone-slot indices at binding 17 via seedVoxelBoneSlots).
        IRRender::createNamedResource<Buffer>(
            "JointTransformBuffer",
            nullptr,
            kMaxShapeDescriptors * sizeof(GPUJointTransform),
            BUFFER_STORAGE_DYNAMIC,
            BufferTarget::SHADER_STORAGE,
            kBufferIndex_JointTransforms
        );
        IRRender::createNamedResource<Buffer>(
            "AnimationParamsBuffer",
            nullptr,
            kMaxShapeDescriptors * sizeof(GPUAnimationParams),
            BUFFER_STORAGE_DYNAMIC,
            BufferTarget::SHADER_STORAGE,
            kBufferIndex_AnimationParams
        );
        SystemId systemId = registerSystem<
            SHAPES_TO_TRIXEL,
            C_ShapeDescriptor,
            const C_WorldTransform,
            AlsoWrites<C_TriangleCanvasTextures>>("ShapesToTrixel");
        auto *p = getSystemParams<System<SHAPES_TO_TRIXEL>>(systemId);
        p->shapeDepthProgram_ =
            IRRender::getNamedResource<ShaderProgram>("ShapesToTrixelDepthProgram");
        p->shapePublishProgram_ =
            IRRender::getNamedResource<ShaderProgram>("ShapesToTrixelPublishProgram");
        p->shapeCasterProgram_ =
            IRRender::getNamedResource<ShaderProgram>("ShapesToTrixelCasterProgram");
        p->shapeOwnerProgram_ =
            IRRender::getNamedResource<ShaderProgram>("ShapesToTrixelOwnerProgram");
        p->shapesFrameDataBuf_ = IRRender::getNamedResource<Buffer>("ShapesFrameDataBuffer");
        p->animationParamsBuf_ = IRRender::getNamedResource<Buffer>("AnimationParamsBuffer");
        // Metal has one active timestamp attachment; dispatch scopes cannot nest
        // inside a per-system GPU timing tag.
        return systemId;
    }

    // Builds a per-tile descriptor stream for every visible shape, uploads
    // it to the SSBO, and returns the total tile count. The batched compute
    // dispatch then runs once per pass, with gl_WorkGroupID.x indexing this
    // buffer — one workgroup per 8×8 pixel tile.
    //
    // Each shape's footprint (shapeTileIsoBounds) is computed at the yaw the
    // shader rasterizes it at, then clipped to the iso pixels the kernel can
    // write on this canvas (@p reachable). Every pass discards a sample outside
    // the canvas guard, so only guaranteed-discard tiles are dropped. The clip
    // must precede the kMaxShapeTileDescriptors cap: a zoomed-in floor's
    // off-canvas footprint alone exceeds it, and the cap truncates the stream
    // row-major, cutting a horizontal band out of whatever shape it lands in.
    static int buildAndUploadTileDescriptors(
        const std::vector<GPUShapeDescriptor> &gpuShapes,
        CanvasShapeGeometry &geometry,
        int effectiveSubdivisions,
        IRRender::SubdivisionMode renderMode,
        const ShapeTileYaw &yaw,
        bool latticeShapes,
        const ShapeIsoRect &reachable,
        int &gridXOut
    ) {
        static thread_local std::vector<ShapeTileDescriptor> tiles;
        tiles.clear();

        const int sub = (renderMode != IRRender::SubdivisionMode::NONE) ? effectiveSubdivisions : 1;

        for (int i = 0; i < static_cast<int>(gpuShapes.size()); ++i) {
            const ShapeTileSpan span = clipShapeTiles(
                shapeTileIsoBounds(gpuShapes[i], sub, yaw, latticeShapes),
                reachable,
                kShapeTileSize
            );
            for (int ty = span.first_.y; ty < span.end_.y; ++ty) {
                for (int tx = span.first_.x; tx < span.end_.x; ++tx) {
                    if (static_cast<int>(tiles.size()) >= kMaxShapeTileDescriptors) {
                        goto upload;
                    }
                    ShapeTileDescriptor tile{};
                    tile.shapeIndex = i;
                    tile.tileIsoOrigin =
                        span.isoOrigin_ + ivec2(tx * kShapeTileSize, ty * kShapeTileSize);
                    tiles.push_back(tile);
                }
            }
        }

    upload:
        const int tileCount = static_cast<int>(tiles.size());
        if (tileCount == 0) {
            gridXOut = 1;
            return 0;
        }
        const ivec2 grid = voxelDispatchGridForCount(tileCount);
        const int paddedCount = grid.x * grid.y;
        ShapeTileDescriptor sentinel{};
        sentinel.shapeIndex = -1;
        while (static_cast<int>(tiles.size()) < paddedCount) {
            tiles.push_back(sentinel);
        }
        geometry.uploadTiles(tiles);
        gridXOut = grid.x;
        return tileCount;
    }
};

} // namespace IRSystem

#endif /* SYSTEM_SHAPES_TO_TRIXEL_H */
