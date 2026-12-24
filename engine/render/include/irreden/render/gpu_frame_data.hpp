#ifndef GPU_FRAME_DATA_H
#define GPU_FRAME_DATA_H

#include <irreden/ir_constants.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/render/render_modes.hpp>
#include <irreden/render/render_settings.hpp>
#include <irreden/render/resource_id.hpp>
#include <cstddef>
#include <cstdint>

namespace IRRender {

/// UBO uploaded once at init time. Contains the distance sentinel values used
/// in both GLSL and Metal shaders to detect "empty" trixels.
struct GlobalConstantsGLSL {
    int kMinTriangleDistance = IRConstants::kTrixelDistanceMinDistance;
    int kMaxTriangleDistance = IRConstants::kTrixelDistanceMaxDistance;
};

struct FrameDataFramebuffer {
    IRMath::mat4 mvpMatrix;
    IRMath::vec2 textureOffset; // TODO: Update in texture scroll system and make
    // a frame data component as well or add as field for shader program
    IRMath::vec2 metalPad_;
};

// MSL rounds a constant-buffer struct up to its own 16-byte alignment and
// validates the bound buffer's length against that rounded size, so
// `sizeof(FrameDataFramebuffer)` must stay a multiple of 16 — `mat4 + vec2`
// alone is 72 and binds short under `MTL_DEBUG_LAYER=1`. GL never checks UBO
// sizes at draw, so only the validation layer sees a violation. Both the
// allocation and the upload derive from `sizeof`, so the tail pad propagates
// on its own; std140 offsets are unchanged because the pad is tail-only.
static_assert(
    sizeof(FrameDataFramebuffer) % 16 == 0,
    "FrameDataFramebuffer size must be a multiple of 16 to match the size MSL "
    "rounds its constant-buffer declaration to"
);

/// Per-frame UBO for the SPRITE_TO_SCREEN pass. The orthographic projection
/// is computed CPU-side from the current viewport (one mat4 per frame, never
/// per-instance) so the vertex shader's per-sprite work stays minimal.
struct FrameDataSpritesToScreen {
    IRMath::mat4 projection_;
};

/// Per-instance entry uploaded into the SpriteInstancesBuffer SSBO consumed
/// by the SPRITE_TO_SCREEN vertex shader. Layout is std430-friendly (vec4
/// alignment, 48 bytes total) so the GLSL and MSL declarations can share
/// the same byte layout. Screen position is the sprite quad's top-left
/// corner in screen-pixel coordinates (Y up); size is in screen pixels.
struct GpuSpriteInstance {
    IRMath::vec4 screenPosSize_; ///< (screenX, screenY, sizeX, sizeY)
    IRMath::vec4 uvRect_;        ///< (u0, v0, u1, v1), normalized to atlas
    IRMath::vec4 tintRgba_;      ///< per-sprite tint, components in [0, 1]
};
static_assert(sizeof(GpuSpriteInstance) == 48, "GpuSpriteInstance must remain 48 bytes (std430)");

/// CPU-side intermediate for the SPRITE_TO_SCREEN gather + sort. Holds the
/// data needed to (a) sort by iso depth back-to-front and (b) group runs of
/// equal texture handles for one drawArraysInstanced call per atlas, then
/// project into a GpuSpriteInstance during upload.
struct SpriteRenderEntry {
    ResourceId textureHandle_ = 0;
    int isoDepth_ = 0; ///< roundHalfUp(pos3DtoDistance(world)); larger = farther
    IRMath::vec2 screenPos_ = IRMath::vec2(0.0f); ///< quad origin, viewport pixels
    IRMath::vec2 size_ = IRMath::vec2(0.0f); ///< viewport pixels: C_Sprite::size_ × output scale
    IRMath::vec4 uvRect_ = IRMath::vec4(0.0f, 0.0f, 1.0f, 1.0f);
    IRMath::vec4 tintRgba_ = IRMath::vec4(1.0f);
};

/// The record in the @c HoveredEntityIdBuffer SSBO (binding 14). The normal
/// render publishes it for the render-time cursor; an event-cursor re-query
/// writes the same layout and exposes it only after its submission completes.
/// Keep byte-identical to @c PickRecord in @c ir_pick_record.glsl and
/// @c ir_pick_record.metal.
struct HoveredEntityIdLayout {
    IRMath::uvec2 entityId_{0u, 0u};
    float depth_{1.0f};
    float gatherDepth_{1.0f};
    IRMath::uvec2 scatterEntityId_{0u, 0u};
    float scatterDepth_{1.0f};
    std::uint32_t scatterOwner_{0u};
};
static_assert(sizeof(HoveredEntityIdLayout) == 32);
static_assert(offsetof(HoveredEntityIdLayout, scatterDepth_) == 24);
static_assert(offsetof(HoveredEntityIdLayout, scatterEntityId_) == 16);

constexpr std::uint32_t kFramebufferFrameDataUniformBufferSize = sizeof(FrameDataFramebuffer);

// Shared with the GPU face-order sorter, emitter, and vertex reader.
constexpr std::uint32_t kFaceSortRecordWords = 4;

// Prefix is an indexed indirect draw command followed by producer depth bounds.
struct SourceVoxelFaceHeader {
    std::uint32_t indexCount_ = 6;
    std::uint32_t count_ = 0;
    std::uint32_t reserved_[3]{}; // firstIndex, baseVertex, baseInstance
    std::uint32_t maxAbsPositionBits_ = 0;
    std::uint32_t maxPriority_ = 0;
    std::uint32_t depthInvalid_ = 0;
};
static_assert(
    offsetof(SourceVoxelFaceHeader, maxAbsPositionBits_) == 20,
    "Source depth metadata follows the five indirect command words"
);
static_assert(
    sizeof(SourceVoxelFaceHeader) == 32, "Source face header matches both shader backends"
);

struct SourceVoxelFace {
    IRMath::vec4 centerAndFace_;
    IRMath::vec4 color_;
    IRMath::uvec4 owner_;
    IRMath::vec4 directSunAndExposure_;
    IRMath::vec4 worldCenterAndAO_;
};
static_assert(sizeof(SourceVoxelFace) == 80, "Source face GPU records have five 16-byte fields");

struct FrameDataTrixelToFramebuffer {
    IRMath::mat4 mpMatrix_;
    IRMath::vec2 canvasZoomLevel_;
    IRMath::vec2 cameraTrixelOffset_;
    IRMath::vec2 textureOffset_;
    /// Raw canvas texel under the cursor (`IRRender::mouseCanvasTexelWorld()`)
    /// in base (÷ effective subdivisions) units; the gather hover-gates on
    /// `floor(displayOrigin) == floor(this × subdivisions + z1 + canvasOffset)`.
    /// Far off-canvas (-1e6) disables hover for the draw.
    IRMath::vec2 mouseHoveredTriangleIndex_;
    /// x = effective subdivisions for smooth-mode hover coord conversion.
    /// y = depth rescale (effSub / canvas renderedSub) applied to rawDist in
    /// f_trixel_to_framebuffer before distanceOffset_ is added, so a world-placed
    /// DETACHED canvas rastered at a capped sub lands in the shared framebuffer
    /// depth units; <= 0 means 1.0 (the world/overlay fast path).
    IRMath::vec2 effectiveSubdivisionsForHover_;
    /// Config: when 0, hovered trixel is not visually highlighted (entity detection still works).
    float showHoverHighlight_;
    /// Added to (rescaled) raw canvas distance before depth normalization. 0 for
    /// world/overlay canvases; for a world-placed per-entity canvas it is the
    /// entity world iso depth in encoded framebuffer units
    /// (pos3DtoDistance(entityPos) * effSub * 8 — the encodeDepthWithFace ×8 over
    /// the ×subdivision depth scale).
    int distanceOffset_ = 0;
    /// Smooth camera Z-yaw forward-scatter data, consumed only by the per-axis
    /// scatter shaders (v_/f_peraxis_scatter). The
    /// cardinal-fast-path gather shaders read only the prefix above, so these
    /// are an std140 append (existing field offsets unchanged → byte-identical
    /// fast path preserved). `perAxisBase_` is the camera-anchored canvas-pixel
    /// origin the recovered faces are placed on screen against
    /// (= trixelOriginOffsetZ1(axisSize) + floor(cameraIso)); the store cell is
    /// inverted through `perAxisStoreFrame_`. `visibleFaceIds_` mirrors
    /// FrameDataVoxelToCanvas (per-slot world FaceId, .w pad).
    IRMath::ivec2 perAxisBase_{0, 0};
    float visualYaw_ = 0.0f;
    /// Raw @c IRRender::DebugOverlayMode value for the per-axis scatter's
    /// instrumentation modes (PER_AXIS_ID / PER_AXIS_ORIGIN); zero or any
    /// lighting-pass mode renders the normal composite. Occupies the std140
    /// pad slot at offset 124, so existing offsets are unchanged.
    int scatterDebugMode_ = 0;
    IRMath::ivec4 visibleFaceIds_{0, 0, 0, 0};
    /// Full source model-to-view quaternion for detached face presentation.
    /// For SOURCE_FACES, the adjacent slot holds the camera view-to-world quaternion;
    /// camera scatter ignores both.
    /// Preserve offsets 144 / 160 so framebuffer resolution remains at 176.
    /// Cardinal gather aliases this as camera iso XY, subdivision mode, and density;
    /// scatterDebugMode_ is 0 when disabled, 1 for presentation lighting, and 2 when
    /// the glitch override mask is published; perAxisBase_ carries its Z1 origin.
    IRMath::vec4 detachedResidual_{0.0f, 0.0f, 0.0f, 1.0f};
    IRMath::vec4 detachedDepthAxis_{1.0f, 1.0f, 1.0f, 0.0f};
    /// Per-axis scatter framebuffer extent (.xy) and visibility-pass flags (.z).
    /// .w != 0 tells the gather the scatter co-renders this frame, so it drops
    /// the stored face bits from its composite key (`compositeCanvasDistance`);
    /// 0 keeps the cardinal key. It follows detachedDepthAxis_ at std140
    /// offset 176; the earlier gather and detached blocks keep their existing
    /// offsets.
    IRMath::vec4 scatterFbResolution_{0.0f, 0.0f, 0.0f, 0.0f};
    /// Depth-color debug mode for the per-axis scatter path. When
    /// depthColorMode_ != 0, the scatter fragment shader evaluates hue from the
    /// interpolated face-corner world depth (smooth continuous gradient, no moiré)
    /// instead of using the pre-baked per-voxel vColor. Matches the SDF twin's
    /// per-pixel evaluation in c_shapes_to_trixel. depthColorExtent_ is the
    /// bounding half-sum (= dColor in applyDepthColor) used to normalize [0,1].
    /// std140-appended at offset 192 — only the scatter shaders read it; the
    /// gather fast path stays byte-identical.
    int depthColorMode_ = 0;
    float depthColorExtent_ = 0.0f;
    /// A zero value means no voxel drawn into this canvas carries a non-zero
    /// per-trixel priority, so f_trixel_to_framebuffer skips the per-fragment
    /// `triangleEntityIds` decode read on the default path
    /// (still read for hovered fragments so picking is unaffected). != 0 = at
    /// least one priority voxel may be present, so the read runs and the tier is
    /// decoded as before. Conservative-TRUE: a false positive only costs the fast
    /// path, never correctness (a skipped read would decode tier 0 anyway, so the
    /// flag-off output is byte-identical). Stamped per canvas from the pool's
    /// priority-voxel count (C_TriangleCanvasTextures::anyPerTrixelPriority_).
    /// Repurposes the former `_depthColorPad0_` std140 slot (offset 200) — a
    /// 4-byte scalar, so no size/offset change and the scatter UBO asserts below
    /// stay valid.
    int anyPerTrixelPriority_ = 0;
    /// Composite depth partition selector. Zero means WORLD content: the gather
    /// (f_trixel_to_framebuffer) clamps `enc` OUT of the reserved near band
    /// (`enc = max(enc, kDepthForegroundCeil + 1)`) — a no-op for every in-budget
    /// demo, so the byte-identical fast path is preserved. != 0 = FOREGROUND
    /// priority: the gather pins this draw's model-frame local iso-depth INTO the
    /// reserved near band (`clamp(enc, kMin, kDepthForegroundCeil)`), so a floating
    /// solid is unconditionally nearer than any world fragment regardless of world
    /// extent. Only the detached composite (ENTITY_CANVAS_TO_FRAMEBUFFER) for a
    /// world-placed C_EntityCanvas with depthPriority_ != 0 uploads a non-zero value; the main
    /// gather + every other producer leave it 0. Repurposes the former
    /// `_depthColorPad1_` std140 slot (offset 204) — no size/offset change, so the
    /// scatter UBO asserts below stay valid.
    int depthPriorityMode_ = 0;
    /// Overflow-lane draw selector. Zero selects the normal per-cell scatter /
    /// gather draws (the only value any non-overflow draw
    /// uploads). 1 = the overflow instanced indirect draw drawPerAxisScatter
    /// issues after the three per-axis cell draws: v_peraxis_scatter then pulls
    /// each instance's {iso cell, colorPacked, encoded distance} entry from the
    /// SSBO at binding 25 (the overflow entry region bindRange'd there) instead
    /// of texelFetching a canvas cell. Read only by the per-axis scatter vertex
    /// shaders; std140-appended (offset 208) so every prior offset — and the
    /// gather shaders reading only the prefix — stays unchanged.
    int overflowMode_ = 0;
    // Sampling contract for the private canvas color, depth and priority.
    int trixelSampleLayout_ = static_cast<int>(TrixelSampleLayout::RECTANGULAR);
    /// Zero disables BODY modulation. Otherwise this is one plus the quantized
    /// reveal factor, leaving all zero-initialized non-entity-canvas draws on
    /// their byte-identical path while still representing factor zero.
    std::uint32_t fogBodyFactorEncoded_ = 0;
    /// RGBA8 unexplored anchor consumed with fogBodyFactorEncoded_.
    std::uint32_t fogUnexploredColorPacked_ = 0;
    /// Frame the per-axis store being scattered is keyed in — the same value
    /// as FrameDataVoxelToCanvas::perAxisStoreFrame_: .xy the store cell of
    /// the frame's iso origin, .z the cardinal index of its view. The scatter
    /// vertex shaders invert a cell through it; `perAxisBase_` only places the
    /// recovered face on screen. std140-appended at offset 224.
    IRMath::ivec4 perAxisStoreFrame_{0, 0, 0, 0};
    /// Gather pixel→canvas map: quad centre in raster-target pixels (.xy) and
    /// canvas texels per raster pixel (.zw). The gather fragment derives its
    /// sampled texel from this (`canvasPositionFromPixel`), so it is written
    /// only by placeGatherQuad together with mpMatrix_; a zero map samples one
    /// texel across the whole quad.
    IRMath::vec4 canvasFromPixel_{0.0f, 0.0f, 0.0f, 0.0f};
    IRMath::ivec2 mouseFramebufferPixel_{-1, -1};
    int hoverResolveMode_ = 0;
    /// `GatherFilterDiagnostic` for this gather draw. Zero (every producer's
    /// default) is the nearest resolve.
    int gatherFilterDiagnostic_ = 0;
    // Zero disables spatial view; otherwise a unit view-to-world quaternion (xyzw).
    IRMath::vec4 cameraViewRotation_ = IRMath::vec4(0.0f);
    IRMath::ivec2 presentedPickSize_{0};
    int presentedPickEnabled_ = 0;
    int presentedPickPadding_ = 0;
};
static_assert(offsetof(FrameDataTrixelToFramebuffer, presentedPickSize_) == 288);
static_assert(
    offsetof(FrameDataTrixelToFramebuffer, cameraViewRotation_) == 272,
    "Spatial view quaternion must append after the gather diagnostic fields"
);
static_assert(
    offsetof(FrameDataTrixelToFramebuffer, visibleFaceIds_) == 128,
    "FrameDataTrixelToFramebuffer::visibleFaceIds_ must land at offset 128 "
    "(distanceOffset_ ends at 112 → perAxisBase_ 112 / visualYaw_ 120 / "
    "scatterDebugMode_ 124, then std140 ivec4 alignment rounds to 128)"
);
static_assert(
    offsetof(FrameDataTrixelToFramebuffer, detachedResidual_) == 144 &&
        offsetof(FrameDataTrixelToFramebuffer, detachedDepthAxis_) == 160 &&
        offsetof(FrameDataTrixelToFramebuffer, scatterFbResolution_) == 176,
    "Scatter UBO tail must std140-append after visibleFaceIds_ (ends at 144): "
    "detachedResidual_ 144 / detachedDepthAxis_ 160 / scatterFbResolution_ 176. "
    "The first two are reserved padding, holding scatterFbResolution_ at "
    "offset 176 for the camera scatter "
    "shader; the gather block stops at visibleFaceIds_, so it stays byte-identical"
);
static_assert(
    offsetof(FrameDataTrixelToFramebuffer, depthColorMode_) == 192,
    "depthColorMode_ must land at offset 192 (scatterFbResolution_ ends at 192); "
    "std140 int is 4-byte aligned, so it follows directly"
);
static_assert(
    offsetof(FrameDataTrixelToFramebuffer, overflowMode_) == 208,
    "overflowMode_ must std140-append after the depthColorMode_ block "
    "(ends at 208) so every prior offset — and the gather shaders reading only "
    "the prefix — stays unchanged"
);
static_assert(
    offsetof(FrameDataTrixelToFramebuffer, trixelSampleLayout_) == 212,
    "Gather sample layout must occupy the scalar slot at byte 212"
);
static_assert(
    offsetof(FrameDataTrixelToFramebuffer, fogBodyFactorEncoded_) == 216 &&
        offsetof(FrameDataTrixelToFramebuffer, fogUnexploredColorPacked_) == 220,
    "Fog composite state must occupy the two trailing scalar slots"
);
static_assert(
    offsetof(FrameDataTrixelToFramebuffer, perAxisStoreFrame_) == 224,
    "perAxisStoreFrame_ must std140-append after the fog composite scalars "
    "(end at 224); only the per-axis scatter vertex shaders read it"
);
static_assert(
    offsetof(FrameDataTrixelToFramebuffer, canvasFromPixel_) == 240,
    "canvasFromPixel_ must std140-append after perAxisStoreFrame_ (ends at 240); "
    "the gather vertex and fragment blocks declare both members"
);
static_assert(offsetof(FrameDataTrixelToFramebuffer, mouseFramebufferPixel_) == 256);
static_assert(offsetof(FrameDataTrixelToFramebuffer, gatherFilterDiagnostic_) == 268);
static_assert(
    sizeof(FrameDataTrixelToFramebuffer) == 304,
    "FrameDataTrixelToFramebuffer size must mirror its std140 GLSL block. The "
    "camera scatter shaders (v_/f_peraxis_scatter) read the appended "
    "perAxisBase_ / visualYaw_ / visibleFaceIds_ and scatterFbResolution_ at "
    "offset 176; depthColorMode_ / depthColorExtent_ at offset 192 carry the "
    "per-pixel depth-color mode for the scatter path; a silent reorder or "
    "resize would corrupt the scatter UBO with no compile diagnostic"
);

/// Places a gather quad (the unit `QuadVAO` square about the origin) at
/// @p center with size @p extent in a raster target of @p targetSize pixels,
/// and writes the gather fragment's pixel→canvas map for a bound canvas of
/// @p textureSize texels. Every gather producer places through this, so the
/// matrix and the map always describe the same quad.
inline void placeGatherQuad(
    FrameDataTrixelToFramebuffer &frameData,
    const IRMath::vec2 &targetSize,
    const IRMath::vec2 &center,
    const IRMath::vec2 &extent,
    const IRMath::vec2 &textureSize
) {
    IRMath::mat4 model = IRMath::translate(IRMath::mat4(1.0f), IRMath::vec3(center, 0.0f));
    model = IRMath::scale(model, IRMath::vec3(extent, 1.0f));
    frameData.mpMatrix_ =
        IRMath::ortho(0.0f, targetSize.x, 0.0f, targetSize.y, -1.0f, 100.0f) * model;
    frameData.canvasFromPixel_ = IRMath::vec4(center, textureSize / extent);
}

struct FrameDataVoxelToCanvas {
    IRMath::vec2 cameraTrixelOffset_;
    IRMath::ivec2 trixelCanvasOffsetZ1_;
    IRMath::ivec2 voxelRenderOptions_;
    IRMath::ivec2 voxelDispatchGrid_;
    int voxelCount_;
    // Smooth-camera-Z-yaw per-axis route selector. See
    // docs/design/per-axis-trixel-canvas-rotation.md. 0 = the normal single-
    // canvas raster (byte-identical to master — this is the only value the
    // single-canvas dispatch ever uploads). 1/2/3 = the per-axis dispatch for
    // the X/Y/Z axis canvas: the voxel→trixel shaders then route ONLY this
    // axis's visible face, reposition its center continuously via
    // pos3DtoPos2DIsoYawed (no cardinal snap), and write the shared world-space
    // depth. Reusing the otherwise-dead std140 padding int keeps the UBO layout
    // (and the size/offset asserts below) unchanged.
    int perAxisRoute_ = 0;
    IRMath::ivec2 canvasSizePixels_;
    // Iso-space cull viewport: voxels whose iso position falls outside
    // [cullIsoMin, cullIsoMax] are skipped.  Matches the CPU chunk mask
    // viewport so the per-voxel test refines chunk boundaries cleanly.
    // Derived from the cull camera (frozen or live) and zoom.
    IRMath::ivec2 cullIsoMin_ = IRMath::ivec2(0);
    IRMath::ivec2 cullIsoMax_ = IRMath::ivec2(0);
    // Z-yaw camera rotation, in radians. visualYaw_ is the canonical
    // continuous angle written by gameplay; rasterYaw_ is the cardinal-snap
    // multiple of pi/2 nearest visualYaw_; residualYaw_ = visualYaw_ -
    // rasterYaw_. The integer trixel rasterizer picks a basis permutation
    // from rasterYaw_; the trixel emit shader applies faceDeform_[face] to
    // its sub-pixel offset in 2D iso space to recover the continuous yaw
    // geometrically.
    float visualYaw_ = 0.0f;
    float rasterYaw_ = 0.0f;
    float residualYaw_ = 0.0f;
    // 0 = world canvas, 1 = detached texture raster, 2 = detached source-face
    // records. Values above zero retain detached raster geometry; value 2
    // selects face-record emission and lighting instead of texture color writes.
    float isDetachedCanvas_ = 0.0f;
    // Per-slot residual-yaw (or SO(3) for DETACHED) deformation packed
    // column-major: .xy = col0, .zw = col1 of `IRMath::faceDeformationMatrix(
    // axis(visibleFaceIds_[slot]), residualYaw_)`. Identity (col0=(1,0),
    // col1=(0,1)) when residualYaw_ == 0. **Indexed by visible-triplet SLOT
    // (0/1/2)**, not by axis — at non-zero cardinal the world face whose
    // matrix lives at slot s changes per `visibleFaceIds_[s]`. std140 vec4
    // array stride is 16 B so this is 48 B; mirrored as `vec4 faceDeform[3]`
    // in the GLSL/Metal UBO declarations. At cardinal 0, the per-slot matrices
    // match the per-axis ones bit-for-bit, so the yaw=0 path stays unchanged.
    IRMath::vec4 faceDeform_[3] = {
        IRMath::vec4(1.0f, 0.0f, 0.0f, 1.0f),
        IRMath::vec4(1.0f, 0.0f, 0.0f, 1.0f),
        IRMath::vec4(1.0f, 0.0f, 0.0f, 1.0f)
    };
    // Per-slot world `FaceId` (0..5 = X_NEG / X_POS / Y_NEG / Y_POS /
    // Z_NEG / Z_POS) — the three camera-visible faces resolved from the
    // camera quaternion via `IRMath::visibleFaceTripletCardinal`. Indexed by
    // visible-triplet slot 0/1/2; `.w` (std140 ivec3 rounds up to
    // ivec4 stride anyway) doubles as the detached re-voxelize coverage marker
    // (0 = an ordinary canvas that emits the exact face footprint; non-zero = a
    // DETACHED_REVOXELIZE canvas whose voxels carry the rotation in their CELL
    // positions and raster at cardinal 0. Such a canvas KEEPS the visible-triplet
    // × exposed-mask gate (SYSTEM_REBUILD_DETACHED_VOXELS recomputes the mask on
    // the rotated cells each frame, so it is correct), and the marker instead
    // tells `c_voxel_to_trixel_stage_{1,2}` to apply conservative-coverage
    // dilation — each surface face grown ±1px along its in-plane iso axes — that
    // closes the sub-cell gaps round-to-cell leaves between adjacent rotated
    // cells). AO / lighting only ever index slots 0..2 (the
    // `& 3` neighbour decode is guarded behind a non-empty, per-axis test, and
    // re-voxelize is not a per-axis route), so the marker is invisible to them.
    // Defaults to {X_NEG, Y_NEG, Z_NEG, 0}, so a UBO that has not been populated
    // renders identically at cardinal 0.
    //
    // Consumed by raster (`c_voxel_to_trixel_stage_{1,2}` — exposed-mask
    // check + per-face micro-position) AND by `c_compute_voxel_ao` /
    // `c_lighting_to_trixel` (decoded slot → world FaceId → six-face
    // outward normal / tangents). Single source of face metadata per
    // design-doc § "AO / lighting agree by construction".
    IRMath::ivec4 visibleFaceIds_ = IRMath::ivec4(0, 2, 4, 0);
    // Model-frame iso depth axis `R⁻¹·(1,1,1)` for the per-voxel occlusion
    // metric. The world canvas and any identity entity keep the default (1,1,1),
    // so `isoDepthAlongAxis` collapses to `x+y+z` and the
    // GRID / identity raster stays byte-identical; a rotated DETACHED canvas
    // uploads `IRMath::isoDepthAxisModel(rotation)` so off-octahedral pitch /
    // roll orders voxels along the entity-rotated axis instead of the snapped
    // (1,1,1). `.w` is std140 padding. std140-appended after visibleFaceIds_
    // (offset 144), so every prior field offset — and the world/GRID fast
    // path — is unchanged; the gather shaders that read only the prefix
    // (AO, lighting) are unaffected and need no declaration update.
    IRMath::vec4 voxelDepthAxis_ = IRMath::vec4(1.0f, 1.0f, 1.0f, 0.0f);
    // World-receive offset for a world-placed detached re-voxelize solid.
    // `.xyz` is the entity's world cell origin
    // (`roundVec3HalfUp(C_WorldTransform::translation_)`, the SAME rounding the
    // composite depth offset uses); `.w` = 1.0 when the solid is world-placed
    // (`C_EntityCanvas::screenLocked_` false, the default), else 0.0. The detached
    // re-voxelize canvas rasters its pool in the pool-centered MODEL frame, so the
    // lighting / sun-shadow passes recover each voxel's WORLD pos as
    // `modelPos + .xyz` and then sample the SHARED world sun-shadow map + 128³
    // light volume there (receive), equivalently to an attached GRID solid. `.w`
    // gates the whole path: 0.0 keeps the screen-locked overlay opt-out
    // byte-identical (no shadow received, light volume disabled). Default
    // (0,0,0,0) so the world canvas + any screen-locked canvas is unchanged.
    // std140-appended after voxelDepthAxis_ (offset 160), so every prior field
    // offset is unchanged and shaders that read only the prefix need no update.
    // Declared by c_lighting_to_trixel (world-space receive) and by
    // c_voxel_to_trixel_stage_{1,2}, which recovers a world-placed detached
    // re-voxelize voxel's world column for the fog cut-face cross-section.
    IRMath::vec4 detachedWorldReceive_ = IRMath::vec4(0.0f, 0.0f, 0.0f, 0.0f);
    // Un-widened (no shadow-feeder sweep) iso cull viewport for the depth-only
    // shadow-feeder path. `.xy` = floor(min), `.zw` = ceil(max) of the SAME
    // viewport `cullIsoMin_/cullIsoMax_` derive from, but BEFORE
    // IRMath::shadowFeederIsoBounds widens it toward the sun. A voxel whose
    // cardinal iso position lies inside [cullIsoMin_, cullIsoMax_] (it passed
    // the compact cull) but OUTSIDE this box is an off-screen shadow FEEDER —
    // it only casts sun shadows via the stage-1 distance bake and is never
    // displayed / lit / picked, so c_voxel_to_trixel_stage_2 skips its
    // colour + entity-id taps (stage 1 still writes its full-resolution depth,
    // which is all the bake + AO read). When sun shadows are off the sweep is
    // zero, so this equals cullIsoMin_/cullIsoMax_ and stage 2 skips nothing —
    // byte-identical. Read only by c_voxel_to_trixel_stage_2; std140-appended
    // after detachedWorldReceive_ (offset 176) so every prior offset is
    // unchanged and the gather shaders that read only the prefix need no update.
    IRMath::ivec4 visibleIsoBounds_ = IRMath::ivec4(0, 0, 0, 0);
    // Reserved; no shader reads it and nothing uploads a non-zero value. Which
    // per-axis pass (store, winner election, colour, overflow append) a dispatch
    // runs is its compiled stage variant. Kept at offset 192 because every
    // binding-7 shader mirrors this std140 layout. The tail lanes pack the
    // shadow-feeder dispatch partition into the 192..208 16-byte std140 stride
    // for full-struct uploads.
    int resolveMode_ = 0;
    // Zero for the full depth-pass compact; nonzero enables the current-frame
    // Hi-Z refine before election and color. Valid for every subdivision mode
    // on a world cardinal canvas, never detached, rotating or revoxelized.
    int occlusionCullMipCount_ = 0;
    // Shadow-feeder dispatch partition. The compact classifies each surviving
    // voxel as visible (inside visibleIsoBounds_) or off-screen shadow feeder,
    // then tail-appends feeders into a SECOND indirect struct; stage 1 rasters that
    // struct in a second dispatch at a strided micro-grid capped to
    // feederSubCap_ per face edge, so feeder trixelDistances (bake-only, never
    // on-screen) cost feederSubCap² micro-cells instead of the full effSub².
    // feederSubCap_ tracks the sun-bake texel density (system_voxel_to_trixel
    // beginTick); == effSub disarms the reduction (byte-identical), and sun
    // shadows off ⇒ zero feeders ⇒ the whole partition is structurally inert.
    int feederSubCap_ = 0;
    // effectiveVoxelCount the compact was dispatched with — the tail base the
    // feeder pass reads from (feeder slot i lives at feederPassTailBase_-1-i).
    // Lands at offset 204, packing the 192..208 std140 row exactly (no tail
    // pad): the runtime feederPass_ flag that once followed moved to a
    // COMPILE-TIME shader specialization (IR_FEEDER_PASS; architect option
    // a′) — the two stage-1 programs are distinct compiled kernels, so no
    // per-dispatch flag upload is needed and the hottest kernel carries none
    // of the feeder branches.
    int feederPassTailBase_ = 0;
    // Overflow scratch layout: region base offsets (in uints) into the unified
    // per-axis resolve scratch bound at kBufferIndex_PerAxisResolveScratch,
    // plus the entry cap. .x = reserved, .y = ctrl base, .z = entry base,
    // .w = cap. Stage 1 reads this in resolve mode 3 on rotating frames.
    // It follows the feeder partition block at std140 offset 208.
    IRMath::ivec4 overflowScratchLayout_ = IRMath::ivec4(0, 0, 0, 0);
    // Overflow-entry canonical-sort step descriptor, read only by
    // c_per_axis_overflow_sort between the mode-3 append and the overflow
    // draw: .x = pass mode (0 sentinel-fill, 1 fused local sort, 2 fused
    // strided slab), .y = bitonic stage size k, and for mode 2 the inclusive
    // stride bit-position window .z = pLo / .w = pHi (at most one fused-slab
    // width apart). std140-appended (offset 224) so every prior offset — and
    // every prefix-declaring binding-7 shader — is unchanged.
    IRMath::ivec4 overflowSortStep_ = IRMath::ivec4(0, 0, 0, 0);
    // Camera rotation that recovers a world-placed detached re-voxelize pool
    // from its view-local frame before fog probes its world columns. Identity
    // preserves the world and screen-locked paths.
    IRMath::vec4 detachedViewToWorld_ = IRMath::vec4(0.0f, 0.0f, 0.0f, 1.0f);
    // Frame the smooth-camera-Z-yaw per-axis store is keyed in: .xy is the
    // store cell of the frame's iso origin (`trixelOriginOffsetZ1(storeSize)`
    // plus `IRMath::perAxisStoreAnchor`), .z the cardinal index of the view the
    // key positions are rotated into, .w unused. The store shaders and every
    // shader that inverts a store cell read this one value, so they agree on
    // `cell <-> world` by construction.
    IRMath::ivec4 perAxisStoreFrame_ = IRMath::ivec4(0, 0, 0, 0);
    // .x non-zero while the fog window this canvas selects against has a
    // ceiling-enabled source live (`IRPrefab::Fog::anyCeilingEnabled` over the
    // observers stage 1 binds). Voxel face selection reads it as one uniform
    // instead of scanning the sources per face, so a FIELD voxel on a frame
    // with no ceiling pays nothing. .yzw unused.
    IRMath::ivec4 fogCeilingEnabled_ = IRMath::ivec4(0, 0, 0, 0);
    IRMath::vec4 cameraViewRotation_ = IRMath::vec4(0.0f);
};

struct FrameDataTrixelToTrixel {
    IRMath::ivec2 cameraTrixelOffset_;
    IRMath::ivec2 trixelCanvasOffsetZ1_;
    IRMath::ivec2 trixelTextureOffsetZ1_;
    IRMath::vec2 texturePos2DIso_;
};

// `firstFontRow` is the glyph's first row in the font buffer; the glyph's
// cell rows follow it. `styleFlags` low byte is the font size (canvas texels
// per glyph texel). `kGlyphStyleLatticeScale` set: the canvas displays lattice
// triangles, so a scaled glyph texel rasters as the exactly scaled triangle
// (fontSize² lattice triangles) rather than a square block of texels. Bits
// 16-19 and 20-23 carry the glyph cell's width and height; the text shader
// reads the cell from them and owns no glyph-set constant.
struct GlyphDrawCommand {
    uint32_t positionPacked; // x | (y << 16)
    uint32_t firstFontRow;
    uint32_t colorPacked; // RGBA as packed uint
    uint32_t distance;
    uint32_t styleFlags = 0;
};
constexpr uint32_t kGlyphStyleLatticeScale = 0x100u;
constexpr uint32_t kGlyphStyleCellWidthShift = 16u;
constexpr uint32_t packGlyphPosition(IRMath::ivec2 pos) {
    return static_cast<uint32_t>(pos.x & 0xFFFF) | (static_cast<uint32_t>(pos.y & 0xFFFF) << 16);
}
constexpr IRMath::ivec2 unpackGlyphPosition(uint32_t packed) {
    return IRMath::ivec2(static_cast<int>(packed & 0xFFFFu), static_cast<int>(packed >> 16u));
}
constexpr uint32_t kGlyphStyleCellHeightShift = 20u;
constexpr uint32_t kGlyphStyleCellMask = 0xFu;

// One image draw, in texels of its target: canvas texels for
// `c_canvas_image_to_trixel`, which reads it from the head of the glyph
// command buffer (`kBufferIndex_GlyphDrawCommands`), and main framebuffer
// pixels for `f_image_to_framebuffer`, which reads it from its frame data. The
// draw visits texels `[clipLo_, clipHi_)`: the bounds of its `origin_` /
// `size_` box, turned about its centre, cut to the target. `unrotate_` is the
// row-major 2x2 matrix (m00, m01, m10, m11) taking a target texel centre's
// offset from the box centre to its offset in the unturned box, identity for
// an axis-aligned draw; a texel whose centre lands outside the box is left
// alone. `uvRect_` (u0, v0, u1, v1) is the source crop mapped onto the
// unclipped box; sampling is quantised to `cell_` x `cell_` texel blocks of
// the unturned box, counted from its top-left. `baseSize_` / `levelCount_`
// describe the bound `MipAtlas`. `posterizeLevels_` 0 leaves the colour alone,
// otherwise each channel snaps to that many levels before the `tintPacked_`
// multiply.
struct CanvasImageCommand {
    IRMath::ivec2 clipLo_ = IRMath::ivec2(0);
    IRMath::ivec2 clipHi_ = IRMath::ivec2(0);
    IRMath::ivec2 origin_ = IRMath::ivec2(0);
    IRMath::ivec2 size_ = IRMath::ivec2(1);
    IRMath::vec4 uvRect_ = IRMath::vec4(0.0f, 0.0f, 1.0f, 1.0f);
    IRMath::ivec2 baseSize_ = IRMath::ivec2(1);
    int32_t levelCount_ = 1;
    int32_t cell_ = 1;
    uint32_t tintPacked_ = 0xFFFFFFFFu;
    int32_t posterizeLevels_ = 0;
    int32_t distance_ = 0;
    int32_t pad_ = 0;
    IRMath::vec4 unrotate_ = IRMath::vec4(1.0f, 0.0f, 0.0f, 1.0f);
};
static_assert(sizeof(CanvasImageCommand) == 96, "must match the shader's CanvasImageCommand");
static_assert(offsetof(CanvasImageCommand, uvRect_) == 32, "uvRect_ must sit on a 16-byte bound");
static_assert(offsetof(CanvasImageCommand, baseSize_) == 48, "baseSize_ must follow uvRect_");
static_assert(offsetof(CanvasImageCommand, distance_) == 72, "distance_ must match the shader");
static_assert(
    offsetof(CanvasImageCommand, unrotate_) == 80, "unrotate_ must sit on a 16-byte bound"
);
// c_canvas_image_to_trixel's workgroup edge, in canvas texels, and the unit
// both image programs read the atlas from: an image unit in the kernel (0 and
// 1 are its canvas colour and distance), a texture unit in
// f_image_to_framebuffer.
constexpr int kCanvasImageGroupSize = 8;
constexpr std::uint32_t kCanvasImageAtlasUnit = 2;

/// Per-frame UBO for the GUI_CANVAS_TO_SCREEN pass.
struct FrameDataGuiCanvasToScreen {
    IRMath::mat4 mpMatrix_;
    /// Screen pixels covered by one GUI canvas texel on each axis.
    IRMath::vec2 texelScreenPx_;
    /// `TrixelSampleLayout` the GUI canvas displays with.
    int sampleLayout_ = 0;
    int pad_ = 0;
};
static_assert(
    sizeof(FrameDataGuiCanvasToScreen) % 16 == 0,
    "FrameDataGuiCanvasToScreen size must be a multiple of 16 to match the size MSL "
    "rounds its constant-buffer declaration to"
);

static_assert(
    offsetof(FrameDataVoxelToCanvas, cameraViewRotation_) == 288,
    "Voxel spatial view quaternion must append after the fog ceiling flag"
);
static_assert(
    offsetof(FrameDataVoxelToCanvas, faceDeform_) == 80,
    "FrameDataVoxelToCanvas::faceDeform_ must align at the 16-byte boundary "
    "GLSL std140 enforces for vec4 arr[3]"
);
static_assert(
    offsetof(FrameDataVoxelToCanvas, visibleFaceIds_) == 128,
    "FrameDataVoxelToCanvas::visibleFaceIds_ must land at offset 128 "
    "(faceDeform_ at 80 + 3 * 16 B = 128). std140 ivec4 alignment is 16 B"
);
static_assert(
    offsetof(FrameDataVoxelToCanvas, voxelDepthAxis_) == 144,
    "FrameDataVoxelToCanvas::voxelDepthAxis_ must land at offset 144 "
    "(visibleFaceIds_ at 128 + 16 B). Appended after the prior last field so "
    "every existing offset — and the world/GRID fast path — stays unchanged"
);
static_assert(
    offsetof(FrameDataVoxelToCanvas, detachedWorldReceive_) == 160,
    "FrameDataVoxelToCanvas::detachedWorldReceive_ must land at offset 160 "
    "(voxelDepthAxis_ at 144 + 16 B). Appended after the prior last field so "
    "every existing offset — and the default screen-locked path — stays unchanged"
);
static_assert(
    offsetof(FrameDataVoxelToCanvas, visibleIsoBounds_) == 176,
    "FrameDataVoxelToCanvas::visibleIsoBounds_ must land at offset 176 "
    "(detachedWorldReceive_ at 160 + 16 B). Appended after the prior last field "
    "so every existing offset — and the shadows-off byte-identical path — stays "
    "unchanged"
);
static_assert(
    offsetof(FrameDataVoxelToCanvas, resolveMode_) == 192,
    "FrameDataVoxelToCanvas::resolveMode_ must land at offset 192 "
    "(visibleIsoBounds_ at 176 + 16 B); every binding-7 shader mirrors the "
    "reserved lane at that std140 offset"
);
static_assert(
    offsetof(FrameDataVoxelToCanvas, occlusionCullMipCount_) == 196,
    "FrameDataVoxelToCanvas::occlusionCullMipCount_ must keep the first "
    "resolveMode tail pad slot at offset 196; "
    "c_voxel_visibility_compact reads it at that std140 offset"
);
static_assert(
    offsetof(FrameDataVoxelToCanvas, feederSubCap_) == 200 &&
        offsetof(FrameDataVoxelToCanvas, feederPassTailBase_) == 204,
    "FrameDataVoxelToCanvas feeder lanes must occupy the int slots after "
    "occlusionCullMipCount_ at offsets 200/204; the compact and stage-1 blocks "
    "read them at those std140 offsets; no pad follows now the visible/feeder "
    "split is compile-time (IR_FEEDER_PASS)"
);
static_assert(
    offsetof(FrameDataVoxelToCanvas, overflowScratchLayout_) == 208,
    "FrameDataVoxelToCanvas::overflowScratchLayout_ must land at offset 208, "
    "appended after the prior last field so every existing offset and store path "
    "stays unchanged"
);
static_assert(
    offsetof(FrameDataVoxelToCanvas, overflowSortStep_) == 224,
    "FrameDataVoxelToCanvas::overflowSortStep_ must land at offset 224; the "
    "overflow-sort shader declares it there and every prefix-reading shader stays unchanged"
);
static_assert(
    offsetof(FrameDataVoxelToCanvas, detachedViewToWorld_) == 240,
    "FrameDataVoxelToCanvas::detachedViewToWorld_ must land at offset 240; the "
    "fog face-selection shaders declare it after overflowSortStep_"
);
static_assert(
    offsetof(FrameDataVoxelToCanvas, perAxisStoreFrame_) == 256,
    "FrameDataVoxelToCanvas::perAxisStoreFrame_ must land at offset 256; every "
    "per-axis store and recovery shader declares it there, after detachedViewToWorld_"
);
static_assert(
    offsetof(FrameDataVoxelToCanvas, fogCeilingEnabled_) == 272,
    "FrameDataVoxelToCanvas::fogCeilingEnabled_ must land at offset 272; the "
    "voxel face-selection stages declare it after perAxisStoreFrame_"
);
static_assert(
    sizeof(FrameDataVoxelToCanvas) == 304,
    "FrameDataVoxelToCanvas size must mirror its std140 GLSL block "
    "(fogCeilingEnabled_ ivec4 append: 272 + 16 = 288)"
);

struct FrameDataSun {
    // xyz = unit vector pointing from surfaces toward the sun; w unused.
    // Live frame data is uploaded by BAKE_SUN_SHADOW_MAP each tick — this
    // default only matters before the first tick.
    IRMath::vec4 sunDirection_ = IRMath::vec4(kDefaultSunDirection, 0.0f);
    float sunIntensity_ = 1.0f;
    float sunAmbient_ = 0.4f;
    int shadowsEnabled_ = 1;
    // Mirrors `RenderSettings::aoEnabled_`. When 0 the AO compute shader
    // short-circuits with a constant 1.0 (no darkening) so the lighting
    // pass treats AO as a no-op. Wired in here rather than in its own UBO
    // because every consumer (AO compute, lighting) already binds
    // FrameDataSun.
    int aoEnabled_ = 1;
    // Orthonormal sun-space basis perpendicular to sunDirection_.
    // U.w is 1 for finite caster coverage, otherwise 0. V.w is 1 while the
    // raster-only bake retains a second distinct depth per texel in the
    // indexed fallback layer (BAKE_SUN_SHADOW_MAP::retainSecondPrimaryDepth_).
    IRMath::vec4 sunBasisU_ = IRMath::vec4(0.0f);
    IRMath::vec4 sunBasisV_ = IRMath::vec4(0.0f);
    // sunPx = floor((dot(p, uHat/vHat) - origin) / texelSize).
    // Legacy single-map fields — kept for backward compat; equal to
    // cascade 0 when CSM is active (cascadeCount_ == 2).
    IRMath::vec2 sunBufferOriginUV_ = IRMath::vec2(0.0f);
    IRMath::vec2 sunBufferTexelSize_ = IRMath::vec2(1.0f);
    // CSM: per-cascade AABB parameters. [0] = near, [1] = far.
    IRMath::vec2 cascadeOriginUV_0_ = IRMath::vec2(0.0f);
    IRMath::vec2 cascadeTexelSize_0_ = IRMath::vec2(1.0f);
    IRMath::vec2 cascadeOriginUV_1_ = IRMath::vec2(0.0f);
    IRMath::vec2 cascadeTexelSize_1_ = IRMath::vec2(1.0f);
    float cascadeSplitDepth_ = 0.0f;
    int cascadeCount_ = 1;
    // Coverage-splat radius in sun texels. The bake atomicMins each caster's
    // depth into a (2·r+1)² box, filling the sun texels a grazing /
    // point-scattered caster footprint leaves empty (the moth-eaten cast-shadow
    // holes). atomicMin makes the box a no-op where nearer geometry already
    // covers a texel, so a saturated-bake host is byte-identical and the fill
    // concentrates on genuinely-empty hole texels; doubles as the kill switch —
    // 0 ⇒ the exact single-write path. Engaged for the cardinal main-canvas bake
    // and the world-placed cast resolve; the C++ driver zeros it for the
    // analytic-caster bake and per-axis resolve dispatches (structural parity
    // with their smooth-yaw paths — see patchSunSplatRadius). See
    // docs/design/sun-shadow-bake-coverage.md.
    float sunSplatMaxTexels_ = 6.0f;
    // Maximum shadow-throw window in sun-Z voxels: the receiver
    // (ir_sun_shadow_sample) rejects an occluder whose sun-Z gap exceeds this,
    // capping how far a caster throws its shadow. Set from the bake / feeder
    // AABB sweep distance (kSunShadowMaxDistance) by BAKE_SUN_SHADOW_MAP each
    // frame so a caster the sweep bakes is receivable at its full throw and the
    // two cannot drift; a shorter window truncates a floating caster's
    // top-face shadow (its farthest-from-floor caster).
    float sunMaxShadowThrow_ = 64.0f;
    // View-aligned caster fallback planes need the camera basis even when
    // the receiving canvas stores world-space geometry. Quaternion xyzw.
    IRMath::vec4 sunCasterViewToWorld_ = IRMath::vec4(0.0f, 0.0f, 0.0f, 1.0f);
    // .x is non-zero when the active world fog has an enabled reveal ceiling
    // and the sun can project caster height beyond its XY footprint. The bake
    // shaders use it as the byte-identity fast path; .y is the scoped legacy
    // pre-cut lane and the remaining lanes preserve std140 alignment.
    IRMath::ivec4 fogCeilingEnabled_{0};
    // Words allocated to the sun record pool bound at slot 28. The GLSL
    // consumers derive the record capacity and every header address from it,
    // so it must describe the buffer bound for the dispatch that reads it.
    // The pool's allocator (BAKE_SUN_SHADOW_MAP) authors it; zero until then.
    std::uint32_t sunRecordBufferWords_ = 0;
    std::uint32_t sunRecordBufferWordsPad_[3] = {0, 0, 0};
};
static_assert(sizeof(FrameDataSun) == 176, "FrameDataSun must match std140 layout");
static_assert(
    offsetof(FrameDataSun, sunRecordBufferWords_) == 160,
    "sunRecordBufferWords_ must follow fogCeilingEnabled_; the Metal mirrors read the 160-byte "
    "prefix before it"
);
static_assert(
    offsetof(FrameDataSun, sunCasterViewToWorld_) == 128,
    "sunCasterViewToWorld_ must align after sunMaxShadowThrow_"
);
static_assert(
    offsetof(FrameDataSun, fogCeilingEnabled_) == 144,
    "fogCeilingEnabled_ must align after sunCasterViewToWorld_"
);
static_assert(offsetof(FrameDataSun, sunBasisU_) == 32, "sunBasisU_ must align after aoEnabled_");
static_assert(
    offsetof(FrameDataSun, sunBufferOriginUV_) == 64,
    "sunBufferOriginUV_ must align after sunBasisV_"
);
static_assert(
    offsetof(FrameDataSun, cascadeOriginUV_0_) == 80,
    "cascadeOriginUV_0_ must start after legacy fields"
);
static_assert(
    offsetof(FrameDataSun, cascadeOriginUV_1_) == 96, "cascadeOriginUV_1_ must align at offset 96"
);
static_assert(
    offsetof(FrameDataSun, cascadeSplitDepth_) == 112, "cascadeSplitDepth_ must align at offset 112"
);
static_assert(
    offsetof(FrameDataSun, cascadeCount_) == 116, "cascadeCount_ must align at offset 116"
);

} // namespace IRRender

#endif /* GPU_FRAME_DATA_H */
