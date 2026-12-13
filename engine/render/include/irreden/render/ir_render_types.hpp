#ifndef IR_RENDER_TYPES_H
#define IR_RENDER_TYPES_H

#include <irreden/ir_math.hpp>
#include <irreden/ir_constants.hpp>
#include <irreden/math/sdf.hpp>
#include <irreden/render/lod_level.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

using namespace IRMath;

namespace IRRender {

/// Opaque handle returned by @c createResource<T>() / @c createNamedResource<T>().
/// Pass to @c getResource<T>() / @c destroyResource<T>().
typedef uint32_t ResourceId;

/// Internal type discriminant used by @c RenderingResourceManager; not used by callers.
typedef uint32_t ResourceType;

/// Single trixel (triangle-pixel) value written by the voxel→trixel compute shaders.
struct TrixelData {
    vec4 color_;
    int distance_;
};

/// UBO uploaded once at init time. Contains the distance sentinel values used
/// in both GLSL and Metal shaders to detect "empty" trixels.
struct GlobalConstantsGLSL {
    int kMinTriangleDistance = IRConstants::kTrixelDistanceMinDistance;
    int kMaxTriangleDistance = IRConstants::kTrixelDistanceMaxDistance;
};

struct FrameDataFramebuffer {
    mat4 mvpMatrix;
    vec2 textureOffset; // TODO: Update in texture scroll system and make
    // a frame data component as well or add as field for shader program
    vec2 metalPad_;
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
    mat4 projection_;
};

/// Per-instance entry uploaded into the SpriteInstancesBuffer SSBO consumed
/// by the SPRITE_TO_SCREEN vertex shader. Layout is std430-friendly (vec4
/// alignment, 48 bytes total) so the GLSL and MSL declarations can share
/// the same byte layout. Screen position is the sprite quad's top-left
/// corner in screen-pixel coordinates (Y up); size is in screen pixels.
struct GpuSpriteInstance {
    vec4 screenPosSize_; ///< (screenX, screenY, sizeX, sizeY)
    vec4 uvRect_;        ///< (u0, v0, u1, v1), normalized to atlas
    vec4 tintRgba_;      ///< per-sprite tint, components in [0, 1]
};
static_assert(sizeof(GpuSpriteInstance) == 48, "GpuSpriteInstance must remain 48 bytes (std430)");

/// CPU-side intermediate for the SPRITE_TO_SCREEN gather + sort. Holds the
/// data needed to (a) sort by iso depth back-to-front and (b) group runs of
/// equal texture handles for one drawArraysInstanced call per atlas, then
/// project into a GpuSpriteInstance during upload.
struct SpriteRenderEntry {
    ResourceId textureHandle_ = 0;
    int isoDepth_ = 0;            ///< roundHalfUp(pos3DtoDistance(world)); larger = farther
    vec2 screenPos_ = vec2(0.0f); ///< quad origin, viewport pixels
    vec2 size_ = vec2(0.0f);      ///< viewport pixels: C_Sprite::size_ × output scale
    vec4 uvRect_ = vec4(0.0f, 0.0f, 1.0f, 1.0f);
    vec4 tintRgba_ = vec4(1.0f);
};

/// The record in the @c HoveredEntityIdBuffer SSBO (binding 14). The normal
/// render publishes it for the render-time cursor; an event-cursor re-query
/// writes the same layout and exposes it only after its submission completes.
/// Keep byte-identical to @c PickRecord in @c ir_pick_record.glsl and
/// @c ir_pick_record.metal.
struct HoveredEntityIdLayout {
    uvec2 entityId_{0u, 0u};
    float depth_{1.0f};
    float gatherDepth_{1.0f};
    uvec2 scatterEntityId_{0u, 0u};
    float scatterDepth_{1.0f};
    std::uint32_t scatterOwner_{0u};
};
static_assert(sizeof(HoveredEntityIdLayout) == 32);
static_assert(offsetof(HoveredEntityIdLayout, scatterDepth_) == 24);
static_assert(offsetof(HoveredEntityIdLayout, scatterEntityId_) == 16);

enum class TrixelSampleLayout : int { RECTANGULAR = 0, LOCAL_TRIANGLES = 1, SOURCE_FACES = 2 };

/// Colour resolve of the camera-following RECTANGULAR gather
/// (`FrameDataTrixelToFramebuffer::gatherFilterDiagnostic_`). A measurement
/// switch, not a presentation setting: docs/design/continuous-camera-zoom.md
/// § "Filtered minification" records why production stays NEAREST. Depth,
/// alpha, entity id and hover always come from the nearest texel.
enum class GatherFilterDiagnostic : int {
    NEAREST = 0,
    /// Box-filtered colour over every texel the pixel footprint touches (the
    /// bleeding control).
    UNRESTRICTED = 1,
    /// The same box, restricted to texels that share the nearest texel's
    /// entity, face slot and flip within a planar depth step.
    OWNER = 2,
};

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
    vec4 centerAndFace_;
    vec4 color_;
    uvec4 owner_;
    vec4 directSunAndExposure_;
    vec4 worldCenterAndAO_;
};
static_assert(sizeof(SourceVoxelFace) == 80, "Source face GPU records have five 16-byte fields");

struct FrameDataTrixelToFramebuffer {
    mat4 mpMatrix_;
    vec2 canvasZoomLevel_;
    vec2 cameraTrixelOffset_;
    vec2 textureOffset_;
    /// Raw canvas texel under the cursor (`IRRender::mouseCanvasTexelWorld()`)
    /// in base (÷ effective subdivisions) units; the gather hover-gates on
    /// `floor(displayOrigin) == floor(this × subdivisions + z1 + canvasOffset)`.
    /// Far off-canvas (-1e6) disables hover for the draw.
    vec2 mouseHoveredTriangleIndex_;
    /// x = effective subdivisions for smooth-mode hover coord conversion.
    /// y = depth rescale (effSub / canvas renderedSub) applied to rawDist in
    /// f_trixel_to_framebuffer before distanceOffset_ is added, so a world-placed
    /// DETACHED canvas rastered at a capped sub lands in the shared framebuffer
    /// depth units; <= 0 means 1.0 (the world/overlay fast path).
    vec2 effectiveSubdivisionsForHover_;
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
    ivec2 perAxisBase_{0, 0};
    float visualYaw_ = 0.0f;
    /// Raw @c IRRender::DebugOverlayMode value for the per-axis scatter's
    /// instrumentation modes (PER_AXIS_ID / PER_AXIS_ORIGIN); zero or any
    /// lighting-pass mode renders the normal composite. Occupies the std140
    /// pad slot at offset 124, so existing offsets are unchanged.
    int scatterDebugMode_ = 0;
    ivec4 visibleFaceIds_{0, 0, 0, 0};
    /// Full source model-to-view quaternion for detached face presentation.
    /// For SOURCE_FACES, the adjacent slot holds the camera view-to-world quaternion;
    /// camera scatter ignores both.
    /// Preserve offsets 144 / 160 so framebuffer resolution remains at 176.
    /// Cardinal gather aliases this as camera iso XY, subdivision mode, and density;
    /// scatterDebugMode_ is 0 when disabled, 1 for presentation lighting, and 2 when
    /// the glitch override mask is published; perAxisBase_ carries its Z1 origin.
    vec4 detachedResidual_{0.0f, 0.0f, 0.0f, 1.0f};
    vec4 detachedDepthAxis_{1.0f, 1.0f, 1.0f, 0.0f};
    /// Per-axis scatter framebuffer extent (.xy) and visibility-pass flags (.z).
    /// .w != 0 tells the gather the scatter co-renders this frame, so it drops
    /// the stored face bits from its composite key (`compositeCanvasDistance`);
    /// 0 keeps the cardinal key. It follows detachedDepthAxis_ at std140
    /// offset 176; the earlier gather and detached blocks keep their existing
    /// offsets.
    vec4 scatterFbResolution_{0.0f, 0.0f, 0.0f, 0.0f};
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
    ivec4 perAxisStoreFrame_{0, 0, 0, 0};
    /// Gather pixel→canvas map: quad centre in raster-target pixels (.xy) and
    /// canvas texels per raster pixel (.zw). The gather fragment derives its
    /// sampled texel from this (`canvasPositionFromPixel`), so it is written
    /// only by placeGatherQuad together with mpMatrix_; a zero map samples one
    /// texel across the whole quad.
    vec4 canvasFromPixel_{0.0f, 0.0f, 0.0f, 0.0f};
    ivec2 mouseFramebufferPixel_{-1, -1};
    int hoverResolveMode_ = 0;
    /// `GatherFilterDiagnostic` for this gather draw. Zero (every producer's
    /// default) is the nearest resolve.
    int gatherFilterDiagnostic_ = 0;
    // Zero disables spatial view; otherwise a unit view-to-world quaternion (xyzw).
    vec4 cameraViewRotation_ = vec4(0.0f);
    ivec2 presentedPickSize_{0};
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
    const vec2 &targetSize,
    const vec2 &center,
    const vec2 &extent,
    const vec2 &textureSize
) {
    mat4 model = translate(mat4(1.0f), vec3(center, 0.0f));
    model = scale(model, vec3(extent, 1.0f));
    frameData.mpMatrix_ = ortho(0.0f, targetSize.x, 0.0f, targetSize.y, -1.0f, 100.0f) * model;
    frameData.canvasFromPixel_ = vec4(center, textureSize / extent);
}

/// Multiplier in the @c encodeDepthWithFace convention (d·8 + flip·4 + face,
/// with the silhouette-riser polarity carrier at bit 2), shared by the
/// world-placed detached-canvas composite and any producer that converts world
/// iso depth or model-frame rawDist into shared framebuffer depth units
/// (×effSub × 8). Mirror of @c kDepthEncodeShift in
/// `ir_iso_common.glsl` / `metal/ir_iso_common.metal`.
constexpr int kDepthEncodeShift = 8;

/// The most-negative @c kDepthForegroundBandWidth codes of the shared
/// `[kTrixelDistanceMinDistance, kTrixelDistanceMaxDistance]` depth range are
/// RESERVED for foreground-priority detached solids. A fragment whose composite
/// `enc` lands in that band is unconditionally nearer (GL_LESS +
/// `normalizeDistance`) than any non-priority "world" fragment, INDEPENDENT of
/// world extent — dominance is by partition membership, not by out-sizing the
/// world iso-depth spread. A fixed additive band cannot dominate unbounded
/// world placement, so this is a disjoint near-plane partition. The radius-200
/// GRID orbit demonstrates the unbounded case. World content is clamped to stay
/// OUT of the band; the clamp is a no-op
/// for every current demo at the effSub-16 cap (it fires only when
/// `cardinalIsoDepth·8 < kDepthForegroundCeil` ≈ world extent far past
/// canvas_stress's r=200 orbit), so the cardinal fast path and all in-budget
/// content stay byte-identical. Mirror in `ir_iso_common.glsl` /
/// `metal/ir_iso_common.metal`. Full model:
/// docs/design/depth-unification-1884-investigation.md §Resolution.
constexpr int kDepthForegroundBandWidth = 16384;
/// Inclusive far edge of the reserved foreground band:
/// `[kTrixelDistanceMinDistance, kDepthForegroundCeil]`. World content is clamped
/// to `>= kDepthForegroundCeil + 1`.
constexpr int kDepthForegroundCeil =
    IRConstants::kTrixelDistanceMinDistance + kDepthForegroundBandWidth;
/// Center of the reserved band. The composite sets `distanceOffset_` to this for
/// a priority entity so its OWN model-frame local iso-depth lands centered in the
/// band and self-occludes correctly; the gather clamps to the band edges so a
/// pathologically deep solid saturates (graceful degradation) instead of escaping.
constexpr int kDepthForegroundBandCenter =
    IRConstants::kTrixelDistanceMinDistance + kDepthForegroundBandWidth / 2;

// A world-extent band assert (`2·4·maxSubdividedIso + 3 < BAND`) is unsatisfiable:
// world placement is unbounded, so
// no sound compile-time `maxSubdividedIso` exists. The partition needs only that
// the reserved band is on the near side and lies inside the encodable range.
static_assert(
    kDepthForegroundCeil < 0,
    "reserved foreground band must be on the near (most-negative) side of the range"
);
static_assert(
    IRConstants::kTrixelDistanceMinDistance <= kDepthForegroundCeil &&
        kDepthForegroundCeil < IRConstants::kTrixelDistanceMaxDistance,
    "foreground band [kMin, kDepthForegroundCeil] must lie inside the encodable depth range"
);

// The reserved band is split into disjoint foreground tiers, selected per fragment
// by `tier = max(perEntityTier,
// perTrixelTier)` at the depth-finalization chokepoint (f_trixel_to_framebuffer).
// More-negative `enc` = nearer (GL_LESS), so a higher tier is a more-negative
// disjoint sub-range of the reserved band — unconditionally in front of every
// lower tier AND of all world content, independent of world extent. Every
// producer that authors no priority stays at the default tier 0.
//
// N = 3: tier 0 = world (clamped OUT of the band), tier 1 = entity-foreground
// (`C_EntityCanvas::depthPriority_`), and tier 2 = a per-trixel override
// (a voxel-authored priority that renders in front even of an entity-foreground
// solid). The K=2 stolen id bits cap the carrier at four tiers;
// raise N only up to that ceiling, else switch to a dedicated attachment.
constexpr int kDepthForegroundTierCount = 3;
// Equal-width split of the reserved band across the N-1 foreground tiers. Each
// tier holds a unit's subdivided local iso-depth spread at the effSub-16 cap; a
// pathologically deep unit saturates against its tier edge (graceful degradation
// — it stays pinned in front and loses only intra-tier depth resolution).
constexpr int kDepthForegroundTierWidth =
    kDepthForegroundBandWidth / (kDepthForegroundTierCount - 1);

// Disjoint sub-range of the reserved band owned by foreground @p tier (1..N-1).
// MORE-negative = higher priority, so tier N-1 sits at the near (most-negative)
// band edge and tier 1 just inside kDepthForegroundCeil; tier 0 (world) has no
// sub-range (it is the out-of-band partition). Mirror: ir_iso_common.{glsl,metal}.
constexpr int depthForegroundTierLo(int tier) {
    return IRConstants::kTrixelDistanceMinDistance +
           (kDepthForegroundTierCount - 1 - tier) * kDepthForegroundTierWidth;
}
constexpr int depthForegroundTierHi(int tier) {
    return depthForegroundTierLo(tier) + kDepthForegroundTierWidth - 1;
}
// Center a priority fragment's model-frame local iso-depth lands on so it
// self-occludes correctly within its tier (per-tier kDepthForegroundBandCenter).
constexpr int depthForegroundTierCenter(int tier) {
    return depthForegroundTierLo(tier) + kDepthForegroundTierWidth / 2;
}

static_assert(kDepthForegroundTierCount >= 2, "need world tier 0 + at least one foreground tier");
static_assert(kDepthForegroundTierWidth > 0, "foreground tier width must be positive");
static_assert(
    (kDepthForegroundTierCount - 1) * kDepthForegroundTierWidth <= kDepthForegroundBandWidth,
    "foreground tiers must fit disjointly inside the reserved band"
);
static_assert(
    depthForegroundTierLo(kDepthForegroundTierCount - 1) == IRConstants::kTrixelDistanceMinDistance,
    "highest-priority tier must start at the near (most-negative) band edge"
);
static_assert(
    depthForegroundTierHi(1) <= kDepthForegroundCeil,
    "lowest-priority foreground tier must stay within the reserved band"
);

// One decode for the partitioned composite `enc`, shared by every CPU consumer
// of a main-framebuffer depth readback: the diagnostic depth probe + tier assert
// (`IRPrefab::DepthProbe`) and the depth-aware CAMERA_CENTER pivot focus
// (`getEffectiveCameraIso`). Keeping the partition in ONE place is what stops a
// consumer from open-coding the N-tier layout and drifting from it.

/// Single-pixel main-framebuffer composite-depth readback.
/// @c normDepth_ is the raw window depth in [0, 1] stored by the depth-test
/// winner across every render path; @c rawDist_ decodes it to the shared
/// trixel-distance units via the exact inverse of @c f_trixel_to_framebuffer's
/// @c normalizeDistance, so the same world point reads the same value
/// regardless of which path produced it.
struct CompositeDepthSample {
    ivec2 pixel_{-1, -1};
    float normDepth_ = 1.0f;
    float rawDist_ = 0.0f;
    bool valid_ = false;
};

/// @c normDepth_ at or above which a @ref CompositeDepthSample is BACKGROUND —
/// the depth clear at the far plane (@c rawDist == @c kTrixelDistanceMaxDistance,
/// i.e. @c normDepth == 1.0) rather than a surface the composite wrote. Any
/// composite-written fragment reads well below it (the canvas_stress canary
/// reads ~0.49), so 0.99 separates the two with wide margin and no dependence
/// on the exact stored distance. Lives beside @ref CompositeDepthSample because
/// every CPU consumer of a readback needs the same background test — the
/// diagnostic probe's depth-write guard (@c IRPrefab::DepthProbe) and the
/// depth-aware pivot derive (@c RenderManager) would otherwise each carry their
/// own copy and drift.
constexpr float kBackgroundNormDepthThreshold = 0.99f;

/// Decoded composite `enc`. @c tier_ 0 is WORLD content, encoded as
/// `iso·kDepthEncodeShift + flip·4 + face` with the riser-polarity carrier at bit
/// 2. A non-zero tier names the reserved foreground sub-range the fragment
/// landed in (1..N-1), and @c iso_ is then the unit's tier-center-relative local
/// model-frame iso depth.
///
/// @c iso_ is in SHARED FRAMEBUFFER depth units — `worldIsoDepth × effSub` — not
/// world units: producers scale by the effective subdivision factor before the
/// ×8 encode. Divide by @ref getVoxelRenderEffectiveSubdivisions to recover a
/// world iso depth.
struct DecodedCompositeDepth {
    int enc_ = 0;
    int tier_ = 0;
    int iso_ = 0;
    int face_ = 0;
    int flip_ = 0;
};

inline float compositeRawDepthFromNormalized(float normalizedDepth) {
    return static_cast<float>(IRConstants::kTrixelDistanceMinDistance) +
           normalizedDepth *
               static_cast<float>(
                   IRConstants::kTrixelDistanceMaxDistance - IRConstants::kTrixelDistanceMinDistance
               );
}

/// depthUnits is framebuffer depth units per world iso unit.
/// Only SOURCE_FACES preserves fractional placement before depth quantization.
inline int canvasWorldDepthOffset(
    vec3 worldPosition, float visualYaw, int depthUnits, TrixelSampleLayout layout
) {
    if (layout == TrixelSampleLayout::SOURCE_FACES) {
        // Quantize continuous geometry only after converting to framebuffer depth units.
        return IRMath::pos3DtoDistanceYawed(
            worldPosition * static_cast<float>(depthUnits),
            visualYaw
        );
    }
    return IRMath::pos3DtoDistanceYawed(vec3(IRMath::roundVec3HalfUp(worldPosition)), visualYaw) *
           depthUnits;
}

/// Hitbox anchor depth in the same integer iso bins as framebuffer hover readback.
/// Bounds picking remains an anchor approximation, not a per-fragment surface query.
inline int pickIsoDepthForWorldPosition(
    vec3 worldPosition,
    float visualYaw,
    int effectiveSub,
    TrixelSampleLayout layout = TrixelSampleLayout::RECTANGULAR
) {
    const int encoded =
        canvasWorldDepthOffset(worldPosition, visualYaw, effectiveSub * kDepthEncodeShift, layout);
    return static_cast<int>(IRMath::floorDiv(encoded, kDepthEncodeShift));
}

/// Partition @p rawDist (a @ref CompositeDepthSample::rawDist_) into tier / iso /
/// face / flip. Pure arithmetic over the constants above — no GPU access.
inline DecodedCompositeDepth decodeCompositeDepth(float rawDist) {
    DecodedCompositeDepth decoded;
    decoded.enc_ = static_cast<int>(IRMath::roundHalfUp(rawDist));
    if (decoded.enc_ <= kDepthForegroundCeil) {
        const int slot =
            (decoded.enc_ - IRConstants::kTrixelDistanceMinDistance) / kDepthForegroundTierWidth;
        decoded.tier_ =
            IRMath::clamp(kDepthForegroundTierCount - 1 - slot, 1, kDepthForegroundTierCount - 1);
    }
    const int encRel =
        decoded.tier_ == 0 ? decoded.enc_ : decoded.enc_ - depthForegroundTierCenter(decoded.tier_);
    const int lowBits = ((encRel % kDepthEncodeShift) + kDepthEncodeShift) % kDepthEncodeShift;
    decoded.face_ = lowBits & 3;
    decoded.flip_ = lowBits >> 2;
    decoded.iso_ = (encRel - lowBits) / kDepthEncodeShift;
    return decoded;
}

/// Row of the main framebuffer's depth attachment holding top-left pixel row
/// @p pixelY. The gather stores raster rows y-up on both backends and each
/// screen pass displays texture row `r` that many rows above the bottom, so the
/// mapping is the same flip on OpenGL and Metal.
inline int compositeDepthTextureRow(int pixelY, int framebufferHeight) {
    return framebufferHeight - 1 - pixelY;
}

/// Top-left pixel whose depth texel is raster texel `resolution / 2`, the texel
/// `RenderManager::getCanvasCenterIso` describes and the default-pivot latch
/// acquires from. `resolution / 2` itself is not that pixel: with an even
/// height the centre line falls between two rows, and the latch's row is the
/// upper one on screen.
inline ivec2 framebufferCenterPixel(ivec2 resolution) {
    return ivec2(resolution.x / 2, resolution.y - 1 - resolution.y / 2);
}

// The per-trixel tier travels voxel authoring → trixel raster → finalization in
// the top K=2 bits of the 64-bit entity id stored in the `triangleEntityIds`
// channel (the only per-texel channel that already reaches finalization). Entity
// ids are allocation counters that never approach 2^62, so the top 2 bits are
// free; a SINGLE decode chokepoint (these helpers + the .glsl/.metal twins) masks
// them off everywhere an id is READ so a non-zero priority can never corrupt a
// picked id (the architect's "neutralize the trap" discipline — no reader
// open-codes the mask). Default priority 0 ⇒ the stored id is unchanged.
constexpr int kEntityIdPriorityBits = 2;
// Shift WITHIN the high 32-bit word (the id's bits 62..63 = the high word's bits
// 30..31). The two 32-bit words are stored as a uvec2 (low = .x, high = .y).
constexpr int kEntityIdPriorityShiftInHighWord = 30;
constexpr std::uint32_t kEntityIdPriorityMaskInHighWord = ((1u << kEntityIdPriorityBits) - 1u)
                                                          << kEntityIdPriorityShiftInHighWord;
// Fog cut-face carrier: bit 29 of the high word, just below the priority tier.
// Set by c_voxel_to_trixel_stage_2 on a fog
// cross-section CUT face; read by c_lighting_to_trixel to force it fully lit.
// Folded into kEntityIdHighWordMask so the SAME decode chokepoint that strips the
// priority tier also strips this — picking never sees it. Mirror of the
// .glsl/.metal kEntityIdCutFaceMaskInHighWord.
constexpr std::uint32_t kEntityIdCutFaceMaskInHighWord = 1u << 29;
// Fog BODY carrier: bit 28 of the high word flags every pixel of a BODY-classed
// subject (VoxelReserved::kFogBody on a voxel set, SHAPE_FLAG_FOG_BODY
// on a shape) and bits 27:20 carry its 8-bit reveal factor. FOG_TO_TRIXEL paints
// a flagged pixel at factor / 255 with no per-pixel field lookup. Entity ids are
// an allocation counter, so bits 27:20 of a live id's high word are zero. Both
// fields are stripped by kEntityIdHighWordMask like the bits above. Mirror of
// the .glsl/.metal kEntityIdFogBody* constants.
constexpr std::uint32_t kEntityIdFogBodyMaskInHighWord = 1u << 28;
constexpr std::uint32_t kEntityIdFogWholeBodyMaskInHighWord = kEntityIdFogBodyMaskInHighWord;
constexpr int kEntityIdFogBodyFactorShiftInHighWord = 20;
constexpr std::uint32_t kEntityIdFogBodyFactorMaskInHighWord =
    0xFFu << kEntityIdFogBodyFactorShiftInHighWord;
// Analytic-surface carrier: bit 19 of the high word. Set on every pixel the
// shape raster writes, so a per-pixel world-position consumer (FOG_TO_TRIXEL's
// line-of-sight gate) can tell an exact analytic surface point from a voxel
// raster point on the lower-corner cell lattice. Entity ids occupy the low
// word plus the flag bits 0..2 of the high word (ir_entity_types.hpp), so bit
// 19 never carries id state; it sits just below the BODY factor field. Stripped
// by kEntityIdHighWordMask like the bits above. Mirror of the .glsl/.metal
// kEntityIdAnalyticSurfaceMaskInHighWord.
constexpr std::uint32_t kEntityIdAnalyticSurfaceMaskInHighWord = 1u << 19;
// Positive provenance of a settled non-detached voxel raster sample.
constexpr std::uint32_t kEntityIdCardinalVoxelMaskInHighWord = 1u << 18;
constexpr std::uint32_t kEntityIdHighWordMask =
    ~(kEntityIdPriorityMaskInHighWord | kEntityIdCutFaceMaskInHighWord |
      kEntityIdFogBodyMaskInHighWord | kEntityIdFogBodyFactorMaskInHighWord |
      kEntityIdAnalyticSurfaceMaskInHighWord | kEntityIdCardinalVoxelMaskInHighWord);
static_assert(
    (kEntityIdCardinalVoxelMaskInHighWord &
     (kEntityIdPriorityMaskInHighWord | kEntityIdCutFaceMaskInHighWord |
      kEntityIdFogBodyMaskInHighWord | kEntityIdFogBodyFactorMaskInHighWord |
      kEntityIdAnalyticSurfaceMaskInHighWord)) == 0u,
    "cardinal voxel provenance must not overlap another carrier field"
);
static_assert(
    kDepthForegroundTierCount <= (1 << kEntityIdPriorityBits),
    "tier count must fit in the K stolen entity-id bits"
);
static_assert(
    (kEntityIdFogBodyFactorMaskInHighWord &
     (kEntityIdPriorityMaskInHighWord | kEntityIdCutFaceMaskInHighWord |
      kEntityIdFogBodyMaskInHighWord)) == 0u,
    "the fog BODY factor field must not overlap another carrier bit"
);

// Reconstruct the 64-bit entity id from its two stored words with the priority
// carrier bits stripped — THE chokepoint every CPU id reader routes through
// (getEntityIdAtMouseTrixel, C_TriangleCanvasTextures::readEntityIdAt). Mirror of
// the .glsl/.metal `decodeEntityId`.
inline std::uint64_t decodeCarrierEntityId(uvec2 packed) {
    return static_cast<std::uint64_t>(packed.x) |
           (static_cast<std::uint64_t>(packed.y & kEntityIdHighWordMask) << 32);
}
inline std::uint32_t decodeCarrierPriority(uvec2 packed) {
    return (packed.y >> kEntityIdPriorityShiftInHighWord) & ((1u << kEntityIdPriorityBits) - 1u);
}
inline bool decodeCarrierCardinalVoxel(uvec2 packed) {
    return (packed.y & kEntityIdCardinalVoxelMaskInHighWord) != 0u;
}
inline bool decodeCarrierFogBody(uvec2 packed) {
    return (packed.y & kEntityIdFogBodyMaskInHighWord) != 0u;
}
// The BODY reveal factor in 0..255; meaningful only when decodeCarrierFogBody.
// Mirror of the .glsl/.metal `decodeFogBodyFactor`.
inline std::uint32_t decodeFogBodyFactor(uvec2 packed) {
    return (packed.y >> kEntityIdFogBodyFactorShiftInHighWord) & 0xFFu;
}

// The scattered fragment depth uses a 16-step band and a priority-major
// face/cell code. These constants mirror ir_iso_common.{glsl,metal}; the code
// must fit within one band or a depth tie could reorder actual occlusion.
constexpr int kScatterCellTieStepShift = 23;     // kScatterCellTieStep = 2^-23
constexpr int kScatterCellTieBandSteps = 16;     // kScatterCellTieBand = 16 * 2^-23
constexpr int kScatterTieMaxCode = (3 << 2) | 3; // code = (rank2 << 2) | cell2
static_assert(
    kScatterTieMaxCode <= kScatterCellTieBandSteps - 1,
    "per-axis scatter tie code overflows its depth band"
);

struct FrameDataVoxelToCanvas {
    vec2 cameraTrixelOffset_;
    ivec2 trixelCanvasOffsetZ1_;
    ivec2 voxelRenderOptions_;
    ivec2 voxelDispatchGrid_;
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
    ivec2 canvasSizePixels_;
    // Iso-space cull viewport: voxels whose iso position falls outside
    // [cullIsoMin, cullIsoMax] are skipped.  Matches the CPU chunk mask
    // viewport so the per-voxel test refines chunk boundaries cleanly.
    // Derived from the cull camera (frozen or live) and zoom.
    ivec2 cullIsoMin_ = ivec2(0);
    ivec2 cullIsoMax_ = ivec2(0);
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
    vec4 faceDeform_[3] = {
        vec4(1.0f, 0.0f, 0.0f, 1.0f), vec4(1.0f, 0.0f, 0.0f, 1.0f), vec4(1.0f, 0.0f, 0.0f, 1.0f)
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
    ivec4 visibleFaceIds_ = ivec4(0, 2, 4, 0);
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
    vec4 voxelDepthAxis_ = vec4(1.0f, 1.0f, 1.0f, 0.0f);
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
    vec4 detachedWorldReceive_ = vec4(0.0f, 0.0f, 0.0f, 0.0f);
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
    ivec4 visibleIsoBounds_ = ivec4(0, 0, 0, 0);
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
    ivec4 overflowScratchLayout_ = ivec4(0, 0, 0, 0);
    // Overflow-entry canonical-sort step descriptor, read only by
    // c_per_axis_overflow_sort between the mode-3 append and the overflow
    // draw: .x = pass mode (0 sentinel-fill, 1 fused local sort, 2 fused
    // strided slab), .y = bitonic stage size k, and for mode 2 the inclusive
    // stride bit-position window .z = pLo / .w = pHi (at most one fused-slab
    // width apart). std140-appended (offset 224) so every prior offset — and
    // every prefix-declaring binding-7 shader — is unchanged.
    ivec4 overflowSortStep_ = ivec4(0, 0, 0, 0);
    // Camera rotation that recovers a world-placed detached re-voxelize pool
    // from its view-local frame before fog probes its world columns. Identity
    // preserves the world and screen-locked paths.
    vec4 detachedViewToWorld_ = vec4(0.0f, 0.0f, 0.0f, 1.0f);
    // Frame the smooth-camera-Z-yaw per-axis store is keyed in: .xy is the
    // store cell of the frame's iso origin (`trixelOriginOffsetZ1(storeSize)`
    // plus `IRMath::perAxisStoreAnchor`), .z the cardinal index of the view the
    // key positions are rotated into, .w unused. The store shaders and every
    // shader that inverts a store cell read this one value, so they agree on
    // `cell <-> world` by construction.
    ivec4 perAxisStoreFrame_ = ivec4(0, 0, 0, 0);
    // .x non-zero while the fog window this canvas selects against has a
    // ceiling-enabled source live (`IRPrefab::Fog::anyCeilingEnabled` over the
    // observers stage 1 binds). Voxel face selection reads it as one uniform
    // instead of scanning the sources per face, so a FIELD voxel on a frame
    // with no ceiling pays nothing. .yzw unused.
    ivec4 fogCeilingEnabled_ = ivec4(0, 0, 0, 0);
    vec4 cameraViewRotation_ = vec4(0.0f);
};

struct FrameDataTrixelToTrixel {
    ivec2 cameraTrixelOffset_;
    ivec2 trixelCanvasOffsetZ1_;
    ivec2 trixelTextureOffsetZ1_;
    vec2 texturePos2DIso_;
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
    ivec2 clipLo_ = ivec2(0);
    ivec2 clipHi_ = ivec2(0);
    ivec2 origin_ = ivec2(0);
    ivec2 size_ = ivec2(1);
    vec4 uvRect_ = vec4(0.0f, 0.0f, 1.0f, 1.0f);
    ivec2 baseSize_ = ivec2(1);
    int32_t levelCount_ = 1;
    int32_t cell_ = 1;
    uint32_t tintPacked_ = 0xFFFFFFFFu;
    int32_t posterizeLevels_ = 0;
    int32_t distance_ = 0;
    int32_t pad_ = 0;
    vec4 unrotate_ = vec4(1.0f, 0.0f, 0.0f, 1.0f);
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
    mat4 mpMatrix_;
    /// Screen pixels covered by one GUI canvas texel on each axis.
    vec2 texelScreenPx_;
    /// `TrixelSampleLayout` the GUI canvas displays with.
    int sampleLayout_ = 0;
    int pad_ = 0;
};
static_assert(
    sizeof(FrameDataGuiCanvasToScreen) % 16 == 0,
    "FrameDataGuiCanvasToScreen size must be a multiple of 16 to match the size MSL "
    "rounds its constant-buffer declaration to"
);

/// How the output canvas is scaled to fill the window.
enum class FitMode { FIT, STRETCH, UNKNOWN };

/// Controls how the voxel→trixel compute pass subdivides trixel cells.
/// - @c NONE          — no subdivision; voxels snap to the nearest trixel
///   grid cell. Fast, pixel-perfect. Equivalent to the old SNAPPED mode.
/// - @c POSITION_ONLY — positions are subdivided by @c subdivisions (no zoom
///   scaling), but SDF/shape evaluation stays at base resolution. Gives
///   smooth entity movement without the GPU cost of full zoom subdivision.
/// - @c FULL          — positions subdivided by @c subdivisions × zoom.
///   Smoothest camera panning but highest GPU cost. Equivalent to the old
///   SMOOTH mode. Changing mode or subdivisions mid-frame stalls the pipeline.
/// @note Currently global (per-frame). Per-entity subdivision modes are future work.
enum class SubdivisionMode { NONE = 0, POSITION_ONLY = 1, FULL = 2 };

namespace detail {

struct SubdivisionModeName {
    std::string_view name_;
    SubdivisionMode mode_;
    bool canonical_;
};

inline constexpr std::array kSubdivisionModeNames{
    SubdivisionModeName{"none", SubdivisionMode::NONE, true},
    SubdivisionModeName{"position_only", SubdivisionMode::POSITION_ONLY, true},
    SubdivisionModeName{"position", SubdivisionMode::POSITION_ONLY, false},
    SubdivisionModeName{"full", SubdivisionMode::FULL, true},
};

} // namespace detail

inline std::optional<SubdivisionMode> subdivisionModeFromString(std::string_view name) {
    for (const auto &entry : detail::kSubdivisionModeNames) {
        if (entry.name_ == name) {
            return entry.mode_;
        }
    }
    return std::nullopt;
}

inline const char *subdivisionModeName(SubdivisionMode mode) {
    for (const auto &entry : detail::kSubdivisionModeNames) {
        if (entry.mode_ == mode && entry.canonical_) {
            return entry.name_.data();
        }
    }
    return "unknown";
}

/// How FULL mode turns a display zoom into its whole-number density factor.
/// - @c NEAREST — the snapped-zoom rule: a zoom is a power of two, and a
///   directly written in-between value takes the nearer density.
/// - @c UP      — the continuous-zoom rule: the density never falls below the
///   zoom, so one backing texel never spans more than its own framebuffer
///   pixels and a nearest fetch only ever minifies.
enum class ZoomDensityRounding { NEAREST = 0, UP = 1 };

/// Raster density (backing texels per iso unit, per axis) of a canvas viewed
/// at @p zoom: the one whole-number consumer of the display zoom. Every other
/// reader of the zoom takes it exactly.
inline int voxelRenderEffectiveSubdivisions(
    SubdivisionMode mode, int baseSubdivisions, vec2 zoom, ZoomDensityRounding rounding
) {
    switch (mode) {
    case SubdivisionMode::NONE:
        return 1;
    case SubdivisionMode::POSITION_ONLY:
        return IRMath::clamp(baseSubdivisions, 1, 16);
    case SubdivisionMode::FULL: {
        const float zoomMax = IRMath::max(zoom.x, zoom.y);
        const int zoomScale = rounding == ZoomDensityRounding::UP
                                  ? static_cast<int>(IRMath::ceil(zoomMax))
                                  : static_cast<int>(IRMath::round(zoomMax));
        return IRMath::clamp(baseSubdivisions * IRMath::max(1, zoomScale), 1, 16);
    }
    }
    return 1;
}

/// Where camera Z-yaw rotation pivots.
/// - @c ORIGIN        — yaw rotates content about the fixed world origin. A
///   panned-off-origin camera swings the scene in an arc. Deterministic and
///   selectable for demos that rely on it.
/// - @c CAMERA_CENTER — yaw rotates content about the world point under screen
///   center (the camera focus), so panning then rotating spins the scene in
///   place. The correction collapses to the default pivot's view offset at
///   `yaw == 0` — zero until a rotation gesture acquires at non-zero yaw — so
///   the cardinal fast path of a session that never does stays byte-identical
///   to @c ORIGIN. Engine default.
enum class RotationPivotMode { ORIGIN = 0, CAMERA_CENTER = 1 };

/// Yaw to hand `IRMath::cameraMoveRelativeToYaw` so a camera pan shifts
/// on-screen content by exactly the requested iso delta under a given pivot.
/// The helper inverts `d effectiveCameraIso / d cameraIso`, which departs from
/// the identity only for the screen-center default pivot, whose focus is
/// derived from the camera. An explicit focus is a fixed world point and
/// @c ORIGIN has no focus: both move the effective camera 1:1 with
/// `cameraIso`, so they take yaw 0 (the helper's identity).
constexpr float
cameraPanYawForPivot(RotationPivotMode mode, bool hasExplicitFocus, float visualYaw) {
    return mode == RotationPivotMode::CAMERA_CENTER && !hasExplicitFocus ? visualYaw : 0.0f;
}

/// Sentinel `entityTransformIndex` marking a voxel as CPU-direct (static):
/// the GPU voxel-position prepass skips it, leaving its binding-5 slot exactly
/// as the CPU pending-range flush wrote it. Every voxel defaults to this, so a
/// scene with no GPU-transformed voxels is byte-identical to the pre-prepass path.
/// The prepass reads the per-voxel slot from the `.w` lane of its local-position
/// SSBO (binding `kBufferIndex_LocalVoxelPositions`, bit-cast to uint) rather
/// than a dedicated buffer — Metal caps buffer indices at 30 and the engine
/// already fills 0..30, so packing the slot into the otherwise-unused padding
/// lane avoids spending a scarce binding point.
constexpr std::uint32_t kVoxelTransformStatic = 0xFFFFFFFFu;
/// Cap on concurrently GPU-transformed voxel sets (= EntityTransformBuffer slots).
/// A set whose `gpuTransformSlot_` meets or exceeds this stays on the CPU path.
/// Matches the `GpuVoxelTransform` array size allocated by `UPDATE_VOXEL_POSITIONS_GPU`.
constexpr int kMaxGpuVoxelTransforms = 4096;

/// Skeletal joint transforms share the same binding-18 `EntityTransformBuffer`:
/// consuming per-voxel transform slots is the same operation a per-bone skin matrix needs.
/// The 4096-slot budget is partitioned so the two allocators can't collide and
/// the prepass's contiguous `[0, maxSlotUsed_]` re-upload can never clobber a
/// joint slot: dynamic voxel-set slots grow UP from 0 and stop at
/// `kJointTransformSlotBase`; `UPDATE_JOINT_MATRICES` carves contiguous joint
/// blocks DOWN from `kMaxGpuVoxelTransforms`. The reserved high region holds
/// `kMaxGpuJointTransforms` slots — e.g. ~34 thirty-joint skeletons, or 1024
/// single-joint rigs — leaving the low region for voxel-set transforms.
constexpr int kMaxGpuJointTransforms = 1024;
/// First slot of the reserved joint region; voxel-set transforms use `[0, this)`.
constexpr int kJointTransformSlotBase = kMaxGpuVoxelTransforms - kMaxGpuJointTransforms;

/// One per GPU-transformed voxel-set, indexed by `C_VoxelSetNew::gpuTransformSlot_`
/// (and by each owned voxel's per-voxel transform index). The compute prepass
/// computes `world = modelToWorld_ * vec4(localPos, 1)`, so this carries the full
/// SO(3)+translation (built CPU-side via `IRMath::sqtToMat4`). Column-major
/// `mat4` matches the GLSL `mat4` / Metal `float4x4` layout byte-for-byte (64 B).
/// Generic by design: the prepass does not distinguish entity transforms from
/// skeletal bone transforms.
struct GpuVoxelTransform {
    mat4 modelToWorld_ = mat4(1.0f);
};

struct GPUUpdateParams {
    int voxelCount_ = 0;
    int padding_[3] = {};
};

/// Cell groups one detached re-voxelize dispatch can resample. A pool hosting
/// more runs `ceil(groups / this)` dispatches; the kernels size their group
/// array from the same number.
constexpr int kRevoxelizeGroupsPerDispatch = 32;

/// One cell group of a detached re-voxelize pool: a rigid voxel set resampled
/// into the pool's shared dest lattice under its own pose. Its dest cells
/// occupy the contiguous slot range `[srcGridMin_.w, srcGridMin_.w +
/// destBase_.w³)`, and its source occupancy+color grid starts at word
/// `srcGridDims_.w` of the pool's concatenated source-grid buffer.
///
/// std140 array element: six 16 B vectors, 96 B.
struct RevoxelizeGroupParams {
    // Group rotation in the canvas's model frame, `(qx, qy, qz, qw)`.
    vec4 rotation_ = vec4(0.0f, 0.0f, 0.0f, 1.0f);
    // xyz = dest cell → group-centered point: `point = cell + destOffset`
    // (the canvas lattice phase minus the group's translation in the canvas).
    vec4 destOffset_ = vec4(0.0f, 0.0f, 0.0f, 0.0f);
    // xyz = the group's per-axis half-cell anchor: composed local minus its
    // roundHalfUp cell (-0.5 on even-sized centered axes, 0 on odd). The
    // resample rotates anchored POINTS, never raw lattice cells.
    vec4 anchor_ = vec4(0.0f, 0.0f, 0.0f, 0.0f);
    // xyz = dest cell of the group's first slot; w = dest cube side.
    ivec4 destBase_ = ivec4(0, 0, 0, 0);
    // xyz = source occupancy grid min cell; w = the group's first dest slot.
    ivec4 srcGridMin_ = ivec4(0, 0, 0, 0);
    // xyz = source occupancy grid dims; w = the grid's first word.
    ivec4 srcGridDims_ = ivec4(0, 0, 0, 0);
};
static_assert(
    sizeof(RevoxelizeGroupParams) == 96,
    "RevoxelizeGroupParams must mirror its std140 GLSL/Metal array element: six "
    "16 B vec4/ivec4 = 96 B."
);

/// Per-frame params for the detached re-voxelize GPU scatter compute. Poses
/// are the only per-frame upload, so upload cost is O(cell groups).
/// Quaternion layout matches `C_LocalTransform`/`IRMath` —
/// `vec4(qx, qy, qz, qw)`, identity `(0,0,0,1)`.
///
/// Two dispatch modes (`dest_.w`):
///   0 — IDENTITY / source path. One thread per LIVE SOURCE voxel; the thread writes
///       `position[slot]` from its
///       resident composed local. The CPU still uploads color + active for these
///       source-indexed slots, so only binding 5 is authored here.
///   1 — INVERSE-RESAMPLE path. One thread per DEST cell of the dispatch's cell
///       groups. Each thread finds its group from its slot, inverse-maps its
///       dest cell into that group's source occupancy+color grid, and on a hit
///       authors `position`/`color`/`active` for the dest slot. Surjective over
///       the dest lattice → hole-free (the forward scatter was not). The CPU
///       skips the color + active uploads in this mode (the GPU fill owns them).
///
/// std140 UBO at `kBufferIndex_RevoxelizeDetachedParams`: three 16 B vectors
/// then `kRevoxelizeGroupsPerDispatch` group elements.
struct RevoxelizeDetachedParams {
    // Mode 0 only: the canvas rotation the source path forward-rotates by.
    vec4 canvasRotation_ = vec4(0.0f, 0.0f, 0.0f, 1.0f);
    // x = thread count of this dispatch (dest slots in mode 1, live source
    // voxels in mode 0); y = cell groups in `groups_`; z = the dispatch's first
    // dest slot; w = inverse mode (0/1).
    ivec4 dest_ = ivec4(0, 0, 0, 0);
    // xyz = the canvas lattice phase: a dest cell rasters at `cell + phase`.
    vec4 phase_ = vec4(0.0f, 0.0f, 0.0f, 0.0f);
    RevoxelizeGroupParams groups_[kRevoxelizeGroupsPerDispatch] = {};
};
static_assert(
    sizeof(RevoxelizeDetachedParams) ==
        48 + kRevoxelizeGroupsPerDispatch * sizeof(RevoxelizeGroupParams),
    "RevoxelizeDetachedParams must mirror its std140 GLSL/Metal UBO block: three "
    "16 B vec4/ivec4 then the group array. A silent reorder or resize would "
    "corrupt the re-voxelize fill's dispatch descriptor with no compile "
    "diagnostic."
);
static_assert(
    offsetof(RevoxelizeDetachedParams, groups_) == 48,
    "RevoxelizeDetachedParams::groups_ must start on the 48 B boundary the "
    "kernels' group array starts on."
);

/// SDF primitive type dispatched to the shapes→trixel compute shader.
/// Canonical definition lives in @ref IRMath::SDF::ShapeType so the math-side
/// SDF helpers (`IRMath::SDF::evaluate`, `boundingHalf`, …) and the renderer
/// stay in lockstep without two parallel enums to keep synchronized.
using ShapeType = IRMath::SDF::ShapeType;

/// Bit-combinable shape flags stored in @c GPUShapeDescriptor::flags. The
/// canonical definition lives in @ref IRMath::SDF::ShapeFlags so the math
/// side and the renderer share one source of truth; the using-declarations
/// below re-export the @c SHAPE_FLAG_* enumerators into @c IRRender so the
/// existing @c IRRender::SHAPE_FLAG_VISIBLE spelling keeps working.
using ShapeFlags = IRMath::SDF::ShapeFlags;
using IRMath::SDF::SHAPE_FLAG_CHECKERBOARD;
using IRMath::SDF::SHAPE_FLAG_DEPTH_COLOR;
using IRMath::SDF::SHAPE_FLAG_FOG_BODY;
using IRMath::SDF::SHAPE_FLAG_FOG_HIDDEN;
using IRMath::SDF::SHAPE_FLAG_FOG_WHOLE_BODY_EXEMPT;
using IRMath::SDF::SHAPE_FLAG_HOLLOW;
using IRMath::SDF::SHAPE_FLAG_MIRROR_X;
using IRMath::SDF::SHAPE_FLAG_MIRROR_Y;
using IRMath::SDF::SHAPE_FLAG_NONE;
using IRMath::SDF::SHAPE_FLAG_VISIBLE;
using IRMath::SDF::SHAPE_FLAG_XRAY_OCCLUDED;

struct GPUShapeDescriptor {
    vec4 worldPosition;
    vec4 params;
    vec4 rotation;
    std::uint32_t shapeType;
    std::uint32_t color;
    std::uint32_t entityId;
    std::uint32_t jointIndex;
    std::uint32_t flags;
    std::uint32_t lodLevel;
    std::uint32_t _padding[2] = {};
};

struct GPUJointTransform {
    vec4 rotation;
    vec4 translation;
    std::uint32_t parentJointIndex;
    std::uint32_t _padding[3] = {};
};

struct GPUAnimationParams {
    float time;
    float speed;
    float phase;
    float _padding0;
    vec4 blend;
};

struct GPUShapesFrameData {
    vec2 cameraTrixelOffset;
    ivec2 trixelCanvasOffsetZ1;
    ivec2 canvasSize;
    int shapeCount;
    // The canvas's analytic caster and shape-aware receiver use the paired
    // cardinal-depth correction. X-ray blending disables both halves.
    int finiteCoverage = 0;
    ivec2 voxelRenderOptions;
    ivec2 cullIsoMin;
    ivec2 cullIsoMax;
    // Z-yaw camera rotation, in radians. Mirrors FrameDataVoxelToCanvas:
    // visualYaw is the canonical continuous angle, rasterYaw is the cardinal
    // multiple of pi/2 nearest visualYaw, residualYaw = visualYaw - rasterYaw.
    // The shapes shader rasterizes at rasterYaw so the SDF surface lands on
    // the same integer voxel lattice as the voxel pool's cardinal-snap raster
    // and applies faceDeform[face] to its sub-pixel offset to recover continuous
    // yaw geometrically.
    float visualYaw = 0.0f;
    float rasterYaw = 0.0f;
    float residualYaw = 0.0f;
    // X dimension of the 2D dispatch grid used by SHAPES_TO_TRIXEL. The shader
    // computes tileIdx = gl_WorkGroupID.x + gl_WorkGroupID.y * tileGridX so
    // the dispatch stays within GL_MAX_COMPUTE_WORK_GROUP_COUNT[0].
    int tileGridX = 1;
    // A value of 1 enables the smooth camera Z-yaw SDF path: full visualYaw
    // queries, continuous center repositioning, and shared world-space x+y+z
    // depth so the SDF composites with the per-axis voxel canvases. A value of
    // 0 keeps the cardinal-snap rasterYaw + faceDeform path. Set per
    // canvas: the rotating main world canvas and entity canvases (whose
    // owner-relative content the composite places at the continuous yaw)
    // turn it on; other canvases keep their faceDeform path. Occupies the first word of
    // the former 8-byte std140 alignment pad before faceDeform (faceDeform stays
    // at offset 80); latticeShapes takes the second word.
    int smoothYawEnabled = 0;
    // A value of 1 makes a density-1 shape a lattice occupant under smooth
    // yaw: the kernel walks the integer lattice with the SDF queried at the
    // continuous yaw and emits the hexagons of the cells the shape covers,
    // anchored on the snapped view cell, instead of the analytical surface
    // that paints a 2x3 diamond at every hit pixel of both parities. Set for
    // entity canvases, whose voxels are lattice cells at every yaw.
    int latticeShapes = 0;
    // Per-face residual-yaw deformation packed column-major: .xy = col0,
    // .zw = col1 of IRMath::faceDeformationMatrix(face, residualYaw).
    // Identity (col0=(1,0), col1=(0,1)) when residualYaw == 0. Indexed by
    // IRMath::kXFace / kYFace / kZFace (0/1/2). std140 vec4 array stride
    // is 16 B so this is 48 B; mirrored as `vec4 faceDeform[3]` in the
    // GLSL/Metal UBO declarations.
    vec4 faceDeform[3] = {
        vec4(1.0f, 0.0f, 0.0f, 1.0f), vec4(1.0f, 0.0f, 0.0f, 1.0f), vec4(1.0f, 0.0f, 0.0f, 1.0f)
    };
    vec4 cameraViewRotation = vec4(0.0f);
};
static_assert(
    offsetof(GPUShapesFrameData, cameraViewRotation) == 128,
    "Shape spatial view quaternion must append after face deformation"
);
static_assert(
    offsetof(FrameDataVoxelToCanvas, cameraViewRotation_) == 288,
    "Voxel spatial view quaternion must append after the fog ceiling flag"
);
static_assert(
    offsetof(GPUShapesFrameData, faceDeform) == 80,
    "GPUShapesFrameData::faceDeform must align at the 16-byte boundary "
    "GLSL std140 enforces for vec4 arr[3]"
);
static_assert(
    sizeof(GPUShapesFrameData) == 144, "GPUShapesFrameData size must mirror its std140 GLSL block"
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
    // Default mirrors RenderManager::m_sunDirection (overhead with small
    // -X / -Y tilt — those match the outward-normal signs of the visible
    // X_FACE / Y_FACE so dot-product shading produces Z > X > Y).
    // Live frame data is uploaded by BAKE_SUN_SHADOW_MAP each tick — this
    // default only matters before the first tick.
    vec4 sunDirection_ = vec4(-0.3f, -0.2f, -0.93f, 0.0f);
    float sunIntensity_ = 1.0f;
    float sunAmbient_ = 0.4f;
    int shadowsEnabled_ = 1;
    // Mirrors `RenderManager::m_aoEnabled`. When 0 the AO compute shader
    // short-circuits with a constant 1.0 (no darkening) so the lighting
    // pass treats AO as a no-op. Wired in here rather than in its own UBO
    // because every consumer (AO compute, lighting) already binds
    // FrameDataSun.
    int aoEnabled_ = 1;
    // Orthonormal sun-space basis perpendicular to sunDirection_.
    // U.w is 1 for finite caster coverage, otherwise 0. V.w is 1 while the
    // raster-only bake retains a second distinct depth per texel in the
    // indexed fallback layer (BAKE_SUN_SHADOW_MAP::retainSecondPrimaryDepth_).
    vec4 sunBasisU_ = vec4(0.0f);
    vec4 sunBasisV_ = vec4(0.0f);
    // sunPx = floor((dot(p, uHat/vHat) - origin) / texelSize).
    // Legacy single-map fields — kept for backward compat; equal to
    // cascade 0 when CSM is active (cascadeCount_ == 2).
    vec2 sunBufferOriginUV_ = vec2(0.0f);
    vec2 sunBufferTexelSize_ = vec2(1.0f);
    // CSM: per-cascade AABB parameters. [0] = near, [1] = far.
    vec2 cascadeOriginUV_0_ = vec2(0.0f);
    vec2 cascadeTexelSize_0_ = vec2(1.0f);
    vec2 cascadeOriginUV_1_ = vec2(0.0f);
    vec2 cascadeTexelSize_1_ = vec2(1.0f);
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
    vec4 sunCasterViewToWorld_ = vec4(0.0f, 0.0f, 0.0f, 1.0f);
    // .x is non-zero when the active world fog has an enabled reveal ceiling
    // and the sun can project caster height beyond its XY footprint. The bake
    // shaders use it as the byte-identity fast path; .y is the scoped legacy
    // pre-cut lane and the remaining lanes preserve std140 alignment.
    ivec4 fogCeilingEnabled_{0};
};
static_assert(sizeof(FrameDataSun) == 160, "FrameDataSun must match std140 layout");
static_assert(
    offsetof(FrameDataSun, sunCasterViewToWorld_) == 128,
    "sunCasterViewToWorld_ must align after sunMaxShadowThrow_"
);
static_assert(
    offsetof(FrameDataSun, fogCeilingEnabled_) == 144, "fogCeilingEnabled_ must be the std140 tail"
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

/// @{
/// @name GPU buffer binding points
/// **CRITICAL:** These indices are hard-coded in both C++ and GLSL/MSL shaders.
/// A mismatch between C++ and the shader is **silent** — no error, just wrong
/// uniforms / garbage data. When adding or renaming a buffer, update the
/// corresponding @c binding or @c [[buffer(N)]] annotation in the shader as well.
constexpr std::uint32_t kBufferIndex_FrameDataUniform = 0;
constexpr std::uint32_t kBufferIndex_GlobalConstantsGLSL = 1;
constexpr std::uint32_t kBufferIndex_FramebufferFrameDataUniform = 2;
constexpr std::uint32_t kFramebufferFrameDataUniformBufferSize = sizeof(FrameDataFramebuffer);
// Slot 2 is a transient alias shared by the screen passes that read it:
// FRAMEBUFFER_TO_SCREEN, FRAMEBUFFER_GLITCH, GUI_CANVAS_TO_SCREEN and
// IMAGE_TO_FRAMEBUFFER each re-assert their own UBO on the slot immediately
// before drawing.
constexpr std::uint32_t kBufferIndex_GuiCanvasToScreenFrameData =
    kBufferIndex_FramebufferFrameDataUniform;
// FRAMEBUFFER_POST_EFFECTS shares the alias the same way: it re-asserts its
// UBO once per enabled frame, before its first draw.
constexpr std::uint32_t kBufferIndex_FramebufferPostEffectsFrameData =
    kBufferIndex_FramebufferFrameDataUniform;
constexpr std::uint32_t kBufferIndex_FramebufferGlitchFrameData =
    kBufferIndex_FramebufferFrameDataUniform;
constexpr std::uint32_t kBufferIndex_ImageToFramebufferFrameData =
    kBufferIndex_FramebufferFrameDataUniform;
constexpr std::uint32_t kBufferIndex_FrameDataUniformIsoTriangles = 3;
// Slot 4 was previously unused; the GPU light-volume seed pass reads
// `LightSourceBuffer` here. Metal caps buffer bindings at 0–30, which
// rules out the 31+ range that would otherwise be a more obvious home
// for this SSBO; future cleanup of the index map can renumber freely.
constexpr std::uint32_t kBufferIndex_LightSourceBuffer = 4;
constexpr std::uint32_t kBufferIndex_SingleVoxelPositions = 5;
constexpr std::uint32_t kBufferIndex_SingleVoxelColors = 6;
constexpr std::uint32_t kBufferIndex_FrameDataVoxelToCanvas = 7;
// Per-pool active-slot bitmask consumed by the visibility-compact compute
// pass (`c_voxel_visibility_compact.{glsl,metal}`). One uint32 per
// `kVoxelActiveMaskBits = 32` voxel slots; bit i mirrors
// `C_VoxelPool::m_voxelColors[i].color_.alpha_ != 0`.
constexpr std::uint32_t kBufferIndex_VoxelActiveMask = 8;
constexpr std::uint32_t kBufferIndex_VoxelSetUnlockedColors = 9;
constexpr std::uint32_t kBufferIndex_FrameDataTrixelToTrixel = 10;
constexpr std::uint32_t kBufferIndex_FontData = 11;
constexpr std::uint32_t kBufferIndex_GlyphDrawCommands = 12;
constexpr std::uint32_t kBufferIndex_VoxelEntityIds = 13;
constexpr std::uint32_t kBufferIndex_HoveredEntityId = 14;
constexpr std::uint32_t kBufferIndex_DebugOverlayData = 15;
// Per-frame params (canvas quat + voxel count) for the detached re-voxelize GPU
// scatter compute. Slot 16 is the available index in the Metal 0–30 range; the
// compute reuses slot 17 (LocalVoxelPositions)
// for its per-pool resident locals SSBO, bound per-canvas before dispatch.
// On Metal, slot 16 ALSO carries the R32I image-atomic scratch
// (kMetalImageAtomicScratchSlot) for the raster kernels that declare it. The
// two never meet in one kernel: the scratch is bound per-kernel via
// metal_pipeline.cpp's functionUsesImageAtomicScratch.
constexpr std::uint32_t kBufferIndex_RevoxelizeDetachedParams = 16;
constexpr std::uint32_t kBufferIndex_LocalVoxelPositions = 17;
// Per-pool source occupancy+color grid for the detached re-voxelize INVERSE
// resample. Each cell has two uints ({colorPacked, materialFlagBone}) and is
// occupied when the alpha byte of colorPacked is non-zero. The inverse-resample
// fill (`c_revoxelize_detached` mode 1)
// binds it here to answer `srcColor(roundHalfUp(R⁻¹·destCell))`. Aliases slot 9
// (the legacy, unused VoxelSetUnlockedColors slot) to stay inside Metal's 0–30
// binding cap; the fill is a standalone dispatch, so nothing else reads slot 9
// while it runs.
constexpr std::uint32_t kBufferIndex_RevoxelizeSourceGrid = kBufferIndex_VoxelSetUnlockedColors;
// Source-face draws borrow the active-mask slot and restore it after use.
constexpr std::uint32_t kBufferIndex_SourceVoxelFaces = kBufferIndex_VoxelActiveMask;
constexpr std::uint32_t kBufferIndex_EntityTransforms = 18;
constexpr std::uint32_t kBufferIndex_UpdateParams = 19;
constexpr std::uint32_t kBufferIndex_ShapeDescriptors = 20;
// SDF-shapes-path scaffolding for future joint deformation (c_shapes_to_trixel_body.glsl,
// slot 21). Not used by the voxel skinning path — voxels use slot 18
// (kBufferIndex_EntityTransforms) for skin matrices and slot 17
// (kBufferIndex_LocalVoxelPositions) for per-voxel bone-slot indices.
constexpr std::uint32_t kBufferIndex_JointTransforms = 21;
constexpr std::uint32_t kBufferIndex_AnimationParams = 22;
// Shape production and shadow receiving borrow the animation slot for
// per-pixel sample owners and restore it after dispatch.
constexpr std::uint32_t kBufferIndex_ShapeSampleOwners = kBufferIndex_AnimationParams;
// Shape and light-volume passes bind their own UBOs to this shared Metal slot.
constexpr std::uint32_t kBufferIndex_ShapesFrameData = 23;
constexpr std::uint32_t kBufferIndex_LightVolumeParams = kBufferIndex_ShapesFrameData;
// Finite fragment lighting borrows the voxel frame slot and restores it after drawing.
constexpr std::uint32_t kBufferIndex_SurfaceLightVolumeParams = kBufferIndex_FrameDataVoxelToCanvas;
constexpr std::uint32_t kBufferIndex_ChunkVisibility = 24;
// The winner census (--count-voxel-winners) borrows the chunk-visibility slot
// for its seen-bit buffer and restores ChunkVisibility after its dispatch.
constexpr std::uint32_t kBufferIndex_VoxelWinnerSeen = kBufferIndex_ChunkVisibility;
constexpr std::uint32_t kBufferIndex_CompactedVoxelIndices = 25;
constexpr std::uint32_t kBufferIndex_IndirectDispatchParams = 26;
// The voxel sun-face count/scan/bake sequence borrows the indirect-params slot
// and restores IndirectDispatchParams before returning.
constexpr std::uint32_t kBufferIndex_SunFaceAdmissionScratch = kBufferIndex_IndirectDispatchParams;
constexpr std::uint32_t kBufferIndex_FrameDataLightingToTrixel = 27;
// Slot 28: feeds only the light-volume propagate shader (voxel-existence
// + SDF-blocker bits). Neither AO nor sun-shadow reads this bitfield SSBO
// (see `kBufferIndex_SunShadowDepthMap` below for the slot-28 alias).
constexpr std::uint32_t kBufferIndex_LightOcclusionGrid = 28;
constexpr std::uint32_t kBufferIndex_FrameDataSun = 29;
constexpr std::uint32_t kBufferIndex_ShapeTileDescriptors = 30;
// Live analytic fog vision circles (FOG_TO_TRIXEL). A tiny per-canvas UBO
// (a handful of vec4 circles + a count) the fog pass reads to mask the scene
// by a smooth, render-resolution vision disc evaluated per pixel from the
// continuous world column — distinct from the voxel-grid fog texture (binding
// 2), which carries only the coarse explored/voxelized memory. Uploaded every
// frame (small, unconditional) so no dirty flag is needed.
//
// ALIASES slot 27 (FrameDataLightingToTrixel): the Metal 0-30 buffer table is
// full, so a new pass must reuse a slot. FOG_TO_TRIXEL is documented to run
// immediately after LIGHTING_TO_TRIXEL (it masks the *lit* canvas), so by the
// time fog dispatches, lighting has finished consuming slot 27 this frame; no
// stage between fog and next-frame lighting reads it, and lighting rebinds 27
// before its own dispatch (the engine's rebind-before-use discipline). Both
// shaders hard-code `27` for this UBO — keep them in lockstep with this alias.
constexpr std::uint32_t kBufferIndex_FogObservers = kBufferIndex_FrameDataLightingToTrixel;
// The main canvas's observer snapshot, read by the fog-composing surface-lit
// framebuffer fragments, which still read lighting at 27. Aliases the slot
// only the TRIXEL_TO_TRIXEL compute reads; TRIXEL_TO_FRAMEBUFFER binds the
// snapshot for its lit draws and restores TrixelToTrixelFrameData after them.
// The same draws sample the fog window at texture unit 8 and the
// line-of-sight field at 9, both above every unit the composite programs use.
constexpr std::uint32_t kBufferIndex_FogSurfaceObservers = kBufferIndex_FrameDataTrixelToTrixel;
constexpr std::uint32_t kFogSurfaceWindowTextureUnit = 8;
constexpr std::uint32_t kFogSurfaceLineOfSightTextureUnit = 9;
// Aliases the light-occlusion-grid slot. The light-volume propagate
// shader reads LightOcclusionGrid; the sun bake writes /
// the sun shadow lookup reads SunShadowDepthMap. TRIXEL_TO_FRAMEBUFFER
// also binds the sun map for analytical-shape and per-axis surface fragments.
// These consumers occupy separate stages and bind their own resource before
// each dispatch or draw; compute scratch must not remain bound for presentation.
constexpr std::uint32_t kBufferIndex_SunShadowDepthMap = kBufferIndex_LightOcclusionGrid;
// RESOLVE_PER_AXIS_SCREEN_DEPTH scatters the three per-axis voxel canvases into
// this scratch SSBO via imageAtomicMin
// (a screen-space front-most iso-depth, main-canvas sized), then blits it
// into the per-axis resolve TEXTURE. The whole resolve runs as its own
// pipeline stage strictly before BAKE_SUN_SHADOW_MAP rebinds slot 28 to the
// SunShadowDepthMap, so the alias is safe — same non-overlapping-stage
// rationale as the LightOcclusionGrid/SunShadowDepthMap alias above. The
// scratch lives on a buffer because Metal has no portable image-atomic
// syntax (see c_voxel_to_trixel_stage_1.metal's distance scratch).
// VOXEL_TO_TRIXEL_STAGE_1 is another transient consumer: it binds its
// winner-election scratch (winnerIds_) here
// for the deterministic color-winner atomicMin, then reads the settled winner
// back. Both the write and the read complete inside that one system's per-axis
// loop, which registers strictly before every slot-28 lighting/occlusion/
// resolve/bake consumer rebinds — same non-overlapping-stage safety, but a
// narrower borrow than the resolve above: it never hands the resource across a
// stage boundary.
// The cardinal winner election is the narrowest transient consumer: for a pool
// whose storeTiesPossible_ flag is set (displaced voxels sharing a rounded cell)
// it binds its own winner buffer (cardinalWinner_) here between the settled
// distance stores and the winner-guarded stage 2, atomicMin-elects the per-cell
// winner, then restores the placeholder — the whole fill/elect/read/restore cycle
// lives inside ONE canvas's tick, upstream of every slot-28 lighting/occlusion/
// resolve/bake consumer. Same non-overlapping-stage safety as the per-axis
// election above; a lattice (unflagged) pool never binds it at all.
constexpr std::uint32_t kBufferIndex_PerAxisResolveScratch = kBufferIndex_LightOcclusionGrid;
// Overflow entries live in PerAxisResolveScratch (slot 28), but
// LIGHTING_TO_TRIXEL's
// overflow-relight dispatch must ALSO sample the sun-depth map — which holds slot
// 28 (kBufferIndex_SunShadowDepthMap) during that stage — so the two cannot share
// it. The relight kernel binds the scratch here instead, aliasing VoxelActiveMask
// (8): a VOXEL_TO_TRIXEL_STAGE_1 input that is dead throughout LIGHTING_TO_TRIXEL
// and rebound by the next frame's stage 1. Same non-overlapping-stage safety as
// the slot-28 aliases; the relight binds it explicitly before its own dispatch.
constexpr std::uint32_t kBufferIndex_OverflowLightingScratch = kBufferIndex_VoxelActiveMask;
// TRIXEL_GLITCH's subject SSBO (header, id -> slot table, per-subject
// records) borrows the active-mask slot too: VOXEL_TO_TRIXEL_STAGE_1 is done
// with it for the frame, and the pass rebinds `VoxelActiveMaskBuffer` there
// after its dispatch, as FOG_TO_TRIXEL's per-axis path does. A storage-table
// slot, so the borrow never shadows a uniform binding on Metal.
constexpr std::uint32_t kBufferIndex_TrixelGlitchSubjects = kBufferIndex_VoxelActiveMask;
// TRIXEL_GLITCH borrows the late-frame lighting slots for its per-axis tile
// worklist. Metal keeps uniform and storage bindings in separate sticky tables,
// then applies storage last, so slots 27 and 29 must clear their storage entries
// before the uniform owners are restored. Slot 28 has a storage owner and is
// restored directly.
constexpr std::uint32_t kBufferIndex_TrixelGlitchTileFlags = kBufferIndex_FrameDataLightingToTrixel;
constexpr std::uint32_t kBufferIndex_TrixelGlitchTileList = kBufferIndex_SunShadowDepthMap;
constexpr std::uint32_t kBufferIndex_TrixelGlitchTileArgs = kBufferIndex_FrameDataSun;
// The per-axis empty-cell pass compacts each canvas's occupied cells into an
// indirect instanced draw, so the scatter rasterizes only non-empty cells instead of sweeping the
// whole worst-case-sized per-axis grid (~12x the cardinal area, mostly empty).
// Aliases slots 25/26: the voxel compaction (VOXEL_TO_TRIXEL_STAGE_1/2) writes
// and consumes them several stages earlier, and SPRITE_TO_SCREEN (the other
// slot-25 consumer) draws after the main framebuffer — same non-overlapping-
// stage rationale as the aliases above. CompactedCells is bound as an SSBO for
// both the compaction write, TRIXEL_GLITCH's transient mark pass and the
// scatter vertex-shader read; CellIndirect is bound as an SSBO for compaction,
// as a dispatch-indirect buffer for the glitch mark, and as the draw-indirect
// buffer for the scatter draw.
constexpr std::uint32_t kBufferIndex_PerAxisCellCompacted = kBufferIndex_CompactedVoxelIndices;
constexpr std::uint32_t kBufferIndex_PerAxisCellIndirect = kBufferIndex_IndirectDispatchParams;
// SPRITE_TO_SCREEN aliases two slots whose prior consumers finish before the
// sprite draw. Safety is enforced by a defensive rebind in
// `SPRITE_TO_SCREEN::bindPipeline()` — both slots are re-asserted to the
// sprite resources immediately before each draw call, displacing any earlier
// occupant. Slot 27 (FrameDataLightingToTrixel) is also used by fog observers;
// slot 25 (CompactedVoxelIndices) is written by
// VOXEL_TO_TRIXEL_STAGE_1 and consumed by STAGE_2. Same Metal 0–30 cap
// rationale as `kBufferIndex_SunShadowDepthMap`.
constexpr std::uint32_t kBufferIndex_SpritesFrameData = kBufferIndex_FrameDataLightingToTrixel;
constexpr std::uint32_t kBufferIndex_SpritesInstances = kBufferIndex_CompactedVoxelIndices;
// GPU particle bindings alias the particle SSBO and UBO onto slots whose other
// consumers run on non-overlapping compute encoders. Both `LightSourceBuffer` (slot 4) and
// `LightVolumeParams` (slot 23) are bound only by the COMPUTE_LIGHT_VOLUME
// stage's seed/propagate dispatches; the particle update and particle render
// passes never run inside that stage's encoder, so the rebind is safe (same
// rationale as `kBufferIndex_SunShadowDepthMap` above). Note: a creation
// that registers BOTH a particle render system and COMPUTE_LIGHT_VOLUME on
// the same canvas must order them so neither dispatch is in flight when the
// other rebinds — the established pipeline order
// (COMPUTE_LIGHT_VOLUME → LIGHTING_TO_TRIXEL → particle render) satisfies
// this.
constexpr std::uint32_t kBufferIndex_GpuParticleData = kBufferIndex_LightSourceBuffer;
constexpr std::uint32_t kBufferIndex_FrameDataGpuParticles = kBufferIndex_LightVolumeParams;
// Stateless particles use a small per-frame UBO (currentTime, emitterCount,
// projection inputs) and a separate
// SSBO holding the emitter descriptor array. Splitting sidesteps the
// observed Metal-side flakiness when nested-struct arrays live in a
// `constant` (UBO) buffer at this size class — the SSBO path uses
// straightforward `device` storage with no implicit layout assumptions.
//
// UBO slot: aliases the long-reserved-but-unused `FrameDataUniform` slot 0.
// The sprite frame UBO cannot share this index because Metal vertex streams
// and vertex-stage buffers occupy the same binding namespace.
// SSBO slot: aliases `kBufferIndex_LightSourceBuffer` (slot 4), already
// shared with `kBufferIndex_GpuParticleData`. Each particle pass rebinds slot 4
// to its own SSBO immediately before dispatch
// (the established trixel pipeline order COMPUTE_LIGHT_VOLUME → particle
// passes guarantees the light volume's seed dispatch finishes before
// either particle pass binds the slot).
constexpr std::uint32_t kBufferIndex_FrameDataStatelessParticles = kBufferIndex_FrameDataUniform;
constexpr std::uint32_t kBufferIndex_StatelessParticleEmitters = kBufferIndex_LightSourceBuffer;
/// @}

/// Maximum number of light sources uploaded per frame to the
/// `LightSourceBuffer` SSBO consumed by the GPU light-volume seed pass.
/// Lights past this cap are silently dropped on the CPU side; the cap is
/// generous for the engine's current "few dozen lights" workloads.
constexpr std::uint32_t kLightVolumeMaxSources = 256;

/// Upper bound on GPU dilation iterations the propagate pass dispatches
/// each frame. `system_compute_light_volume` picks an adaptive iteration
/// count per frame from the gathered lights' max `C_LightSource::radius_`
/// and clamps it to this constant — small-radius scenes pay only for the
/// iterations they need, while pathological per-cell costs on weaker GPU
/// drivers (WSLg Mesa-d3d12, integrated Intel GL) stay bounded. Phase 1c
/// Radius-class passes share a per-frame budget derived from this cap.
constexpr int kLightVolumePropagateIterations = 32;

constexpr int kLightVolumeFlagHasSpot = 1 << 0;

/// CPU mirror of the `LightSource` GPU struct uploaded to the
/// `LightSourceBuffer` SSBO. One entry per active `C_LightSource`
/// entity. Layout follows std430: every member is a `vec4` so the GPU
/// stride is 80 bytes per record. Decoded in `c_seed_light_volume` for seeding
/// and propagation, and in `c_lighting_to_trixel` for spot-cone consumption.
struct GPULightSource {
    /// xyz = the volume texel origin the seed writes to: the light's
    /// world voxel origin (round-half-up of `C_WorldTransform.translation_`)
    /// for in-window lights, or the per-axis-clamped window-boundary cell for
    /// an out-of-window light (see `gatherLightSources`); w = `LightType`
    /// cast to float. This is the SEED cell, NOT the light's apex — the spot
    /// cone reads `trueOriginVoxel_` for the true apex.
    vec4 originAndType_ = vec4(0.0f);
    /// xyz = emissive RGB in [0, 1]; w = intensity scalar.
    vec4 colorAndIntensity_ = vec4(0.0f);
    /// xyz = unit direction (SPOT cone axis / DIRECTIONAL ray; unused for
    /// EMISSIVE / POINT); w = radius in voxel cells (clamped to
    /// `kLightVolumePropagateIterations`).
    vec4 directionAndRadius_ = vec4(0.0f);
    /// x = cone aperture in degrees (SPOT only); y = seed residual alpha
    /// in (0, 1] — 1.0 for lights inside the camera-anchored window,
    /// boundary-distance-discounted for lights seeded at the clamped
    /// window edge (see `gatherLightSources`); zw = std430 padding.
    vec4 coneAndSeedAlpha_ = vec4(0.0f);
    /// xyz = the light's TRUE world voxel origin (unclamped apex), used by
    /// `c_lighting_to_trixel`'s spot-cone factor so an out-of-window spot's
    /// cone stays oriented from its real apex rather than the clamped seed
    /// cell. Equals `originAndType_.xyz` for in-window lights. w = std430 padding.
    vec4 trueOriginVoxel_ = vec4(0.0f);
};
static_assert(sizeof(GPULightSource) == 80, "GPULightSource must match std430 layout");

/// CPU mirror of the propagate pass UBO. Uploaded each frame by
/// `system_compute_light_volume`. Read by `c_seed_light_volume.glsl`,
/// `c_propagate_light_volume.glsl`, and `c_lighting_to_trixel.glsl`.
struct LightVolumeParams {
    /// Must match `kLightVolumeSize` in
    /// `component_canvas_light_volume.hpp` (128 today).
    int gridSize_ = 128;
    /// `kLightVolumeSize / 2` — half-extent for world ↔ texel offset.
    int halfExtent_ = 64;
    /// Number of valid entries in the `LightSourceBuffer` SSBO this frame.
    int lightCount_ = 0;
    /// Per-pass alpha decrement. A mixed-radius frame uploads one complete
    /// params block per radius class; single-class frames retain one upload.
    /// The struct default mirrors the global cap so a fresh `LightVolumeParams{}`
    /// behaves like today's 32-cell radius before the first per-frame write.
    float stepFalloff_ = 1.0f / 32.0f;
    /// Camera-anchored origin. The 128³ light volume is centered on this world
    /// voxel each frame so a panned camera
    /// keeps lights in-range. Stored as `ivec4` for std140 alignment;
    /// `.xyz` is the volume origin and `.w` is `kLightVolumeFlagHasSpot`.
    ivec4 worldOriginVoxel_ = ivec4(0);
    /// Texel origin of the workgroup-aligned propagation box; w is the first
    /// light index seeded by the current radius-class pass.
    ivec4 propagationOrigin_ = ivec4(0);
};
static_assert(sizeof(LightVolumeParams) == 48, "LightVolumeParams must match std140 layout");

/// Camera-anchored light-occlusion SSBO header. Written to the first 16 bytes
/// of `LightOcclusionGridBuffer` each
/// frame by `system_build_light_occlusion_grid`; the voxel + SDF-blocker
/// bitfields occupy the remainder (see `kLightOcclusionHeaderByteSize`
/// consumers in `system_build_light_occlusion_grid.hpp` and the SSBO
/// declarations in `c_propagate_light_volume.glsl` /
/// `metal/c_propagate_light_volume.metal`). The header avoids a second
/// buffer slot — Metal compute encoders share one global
/// `setBuffer(slot)` table per encoder, so a UBO and SSBO at the same
/// slot fight; embedding the header in the SSBO sidesteps the conflict
/// entirely. `.xyz` is the world voxel that maps to local cell
/// `(0,0,0)`; `.w` is reserved.
struct LightOcclusionGridHeader {
    ivec4 worldOriginVoxel_ = ivec4(0);
};
static_assert(
    sizeof(LightOcclusionGridHeader) == 16, "LightOcclusionGridHeader must match std430 layout"
);

// One entry per dispatched tile in the batched shapes→trixel pass.
// shapeIndex picks the ShapeDescriptor; tileIsoOrigin is the iso-space
// origin of this tile's 8×8 pixel footprint (already pre-aligned on CPU).
struct ShapeTileDescriptor {
    int shapeIndex = 0;
    int _pad0 = 0;
    ivec2 tileIsoOrigin = ivec2(0);
};

/// Single GPU particle record uploaded to the `GpuParticleData` SSBO, containing
/// position, velocity, lifetime, and color.
///
/// Layout matches std430:
///   offset 0..11   position_  (vec3, 12 B)
///   offset 12..15  lifetime_  (float, 4 B — fills vec3 trailing pad)
///   offset 16..27  velocity_  (vec3, 12 B)
///   offset 28..31  color_     (uint32, 4 B — fills vec3 trailing pad)
/// Total 32 B per record. See `c_update_gpu_particles.glsl` and
/// `c_render_gpu_particles_to_trixel.glsl` for the GPU mirror.
///
/// Lifetime semantics: `lifetime_ <= 0.0f` means the slot is dead; both the
/// update and render compute kernels skip such slots. Setting `lifetime_ = 0`
/// is the canonical way to despawn from the CPU side.
struct GpuParticle {
    vec3 position_ = vec3(0.0f);
    float lifetime_ = 0.0f;
    vec3 velocity_ = vec3(0.0f);
    std::uint32_t color_ = 0u;
};
static_assert(sizeof(GpuParticle) == 32, "GpuParticle must match std430 layout");

/// Per-frame UBO for both the update and render-to-trixel particle compute
/// passes. The render pass ignores the `*Update*` fields and vice versa, but
/// they share one UBO so a single CPU upload feeds both dispatches.
struct FrameDataGpuParticles {
    // Update-pass fields:
    float deltaTime_ = 0.0f;
    std::uint32_t particleCount_ = 0u;
    std::uint32_t _updatePad0_ = 0u;
    std::uint32_t _updatePad1_ = 0u;
    // Render-pass fields (mirror the trixel-canvas projection inputs):
    vec2 cameraTrixelOffset_ = vec2(0.0f);
    ivec2 trixelCanvasOffsetZ1_ = ivec2(0);
    ivec2 canvasSizePixels_ = ivec2(0);
    // (SubdivisionMode, effective subdivisions), as the voxel passes take it.
    ivec2 voxelRenderOptions_ = ivec2(0);
};
static_assert(
    sizeof(FrameDataGpuParticles) == 48, "FrameDataGpuParticles must match std140 layout"
);

/// GPU particle pool capacity per pool entity. Phase 1 caps the pool at this
/// fixed size; per-biome configurable capacity lands in Phase 2.
constexpr std::uint32_t kGpuParticlePoolCapacity = 4096u;

/// Cap on the number of stateless emitters per canvas. The 32 B header lives
/// in a UBO (slot 0); the emitter descriptors live in an SSBO (slot 4) —
/// only the header is subject to the 16 KB UBO guarantee. At 64 emitters
/// × 80 B = 5 120 B, the SSBO is a comfortable fit for Phase 1 workloads.
/// Tunable via a Phase 2 follow-up when real biome workloads land.
constexpr std::uint32_t kMaxStatelessEmitters = 64u;

/// Cap on particles per stateless emitter. The render dispatch fires
/// `emitterCount * kMaxParticlesPerEmitter` threads; threads with
/// `subIndex >= particlesPerEmitter` early-out, so a per-emitter
/// runtime cap of less than this constant pays its own way.
/// SYNC: kMaxParticlesPerEmitter must match the identically-named define in
/// c_render_stateless_particles_to_trixel.glsl and the Metal constant in
/// c_render_stateless_particles_to_trixel.metal — all three decompose gid
/// the same way; a value change in one that misses the others silently
/// breaks thread ID decomposition.
constexpr std::uint32_t kMaxParticlesPerEmitter = 256u;

/// Stateless particle emitter descriptor. Particles have no per-frame stored
/// state; each shader thread reconstructs its
/// particle's position and color from `(emitter, subIndex, currentTime)` via
/// a closed-form gravity-with-jitter trajectory. The descriptor is purely an
/// input — the GPU never mutates it.
///
/// Layout is std430 (vec3 fields naturally followed by a trailing float use
/// the 4-byte pad slot, so each row is 16 B — coincidentally std140-
/// compatible). Five rows total = 80 B per emitter.
///   row 0: origin_.xyz                 | baseLifetimeSeconds_
///   row 1: baseVelocity_.xyz           | spawnRate_
///   row 2: gravity_.xyz                | baseColorPacked_
///   row 3: positionJitter_.xyz         | emitterFlags_
///   row 4: velocityJitter_.xyz         | particlesPerEmitter_
struct GpuParticleEmitter {
    vec3 origin_ = vec3(0.0f);
    float baseLifetimeSeconds_ = 1.0f;
    vec3 baseVelocity_ = vec3(0.0f);
    float spawnRate_ = 1.0f;
    vec3 gravity_ = vec3(0.0f);
    std::uint32_t baseColorPacked_ = 0u;
    vec3 positionJitter_ = vec3(0.0f);
    std::uint32_t emitterFlags_ = 0u;
    vec3 velocityJitter_ = vec3(0.0f);
    std::uint32_t particlesPerEmitter_ = 0u;
};
static_assert(
    sizeof(GpuParticleEmitter) == 80,
    "GpuParticleEmitter must match std430 layout (80 B per emitter)"
);

/// Per-frame UBO header for the stateless particle render pass: inputs
/// (`currentTime_`, canvas projection
/// parameters) plus emitter count. The descriptor array lives in a
/// separate SSBO so the layout is straightforward `device` storage on
/// Metal rather than `constant` (UBO) storage, which sidestepped layout
/// flakiness with nested-struct arrays during Phase 1 bring-up.
///
/// `voxelRenderOptions_` mirrors `FrameDataVoxelToCanvas::voxelRenderOptions_`
/// (renderMode, effectiveSubdivisions). The particle pass reads it so each
/// particle paints a subdivision-scaled voxel diamond — same micro-position
/// walk the voxel pool uses — instead of a single 2×3 diamond regardless of
/// zoom. Without this the particle "voxels" stay at base resolution while
/// the voxel/SDF paths refine to sub² micro-cells per voxel under FULL mode,
/// and the two read as different sizes in the same frame.
struct FrameDataStatelessParticles {
    float currentTime_ = 0.0f;
    std::uint32_t emitterCount_ = 0u;
    vec2 cameraTrixelOffset_ = vec2(0.0f);
    ivec2 trixelCanvasOffsetZ1_ = ivec2(0);
    ivec2 canvasSizePixels_ = ivec2(0);
    ivec2 voxelRenderOptions_ = ivec2(0);
    ivec2 _padding_ = ivec2(0);
};
static_assert(
    sizeof(FrameDataStatelessParticles) == 48,
    "FrameDataStatelessParticles must match std140 layout (48 B header)"
);

struct VoxelIndirectDispatchParams {
    std::uint32_t numGroupsX = 0;
    std::uint32_t numGroupsY = 0;
    std::uint32_t numGroupsZ = 0;
    std::uint32_t visibleCount = 0;
    std::uint32_t completedGroups = 0;
    std::uint32_t uniqueVisibleCount = 0;
    std::uint32_t winningVoxelCount = 0;
    std::uint32_t _padding = 0;
};
static_assert(
    sizeof(VoxelIndirectDispatchParams) == 32, "Indirect parameter ABI must remain 32 bytes"
);
static_assert(
    offsetof(VoxelIndirectDispatchParams, uniqueVisibleCount) == 5 * sizeof(std::uint32_t),
    "Visibility compact shaders write the unique count at indirect word 5"
);
static_assert(
    offsetof(VoxelIndirectDispatchParams, winningVoxelCount) == 6 * sizeof(std::uint32_t),
    "Voxel winner count shaders write the distinct count at indirect word 6"
);

// GPU indirect draw-args for the per-axis empty-cell compaction composite
// start with five uints byte-identical to GL's DrawElementsIndirectCommand and
// Metal's MTLDrawIndexedPrimitivesIndirectArguments,
// so one compaction kernel fills a buffer both backends issue an indirect
// instanced draw from. The compaction resets instanceCount to 0 and
// atomic-appends one occupied cell per increment (the append index is the
// instance id); indexCount is the quad index count, the rest stay 0. Padded to
// 32 B; the three per-axis structs are spaced kPerAxisCellIndirectStrideBytes
// apart so each sits at an SSBO-bindRange-aligned offset for the compaction
// write (mirrors VoxelIndirectDispatchParams's kPerAxisSsboAlignBytes spacing).
struct PerAxisCellDrawCommand {
    std::uint32_t indexCount = 0;
    std::uint32_t instanceCount = 0;
    std::uint32_t firstIndex = 0;
    std::uint32_t baseVertex = 0;
    std::uint32_t baseInstance = 0;
    std::uint32_t _padding[3] = {};
};
constexpr std::ptrdiff_t kPerAxisCellIndirectStrideBytes = 256;

// Per-axis empty-cell compaction also feeds the GPU compute stages (AO /
// sun-shadow / lighting / resolve-scatter) via indirect dispatch, so they
// process only occupied cells instead of the full worst-case (2W)(W+H) grid.
// A VoxelIndirectDispatchParams block (numGroupsX/Y/Z, visibleCount) sits in each
// axis's 256 B slot-26 region at a fixed offset ABOVE the 32 B
// PerAxisCellDrawCommand so the draw-indirect args and the compute-indirect args
// coexist in one region. The compaction (c_per_axis_cell_compact) only
// atomic-appends into instanceCount; a separate cheap c_per_axis_cell_finalize
// pass then derives numGroupsX/Y/Z + visibleCount from that final count (split
// out to keep the compaction's hot full-grid scan barrier-free).
// `dispatchComputeIndirect` reads numGroupsX/Y/Z from that offset; the compute
// kernels read `visibleCount` from the same SSBO region for the in-shader bound
// guard.
constexpr std::ptrdiff_t kPerAxisCellDispatchArgsOffsetBytes = 32;
// Axis zero also owns the overflow dispatch, authored from the settled append
// count by c_per_axis_cell_finalize and consumed by both overflow passes: the
// relight in LIGHTING_TO_TRIXEL and the fog paint in FOG_TO_TRIXEL.
constexpr std::ptrdiff_t kOverflowLightingDispatchArgsOffsetBytes = 64;
static_assert(
    kOverflowLightingDispatchArgsOffsetBytes >=
    kPerAxisCellDispatchArgsOffsetBytes + sizeof(VoxelIndirectDispatchParams)
);
static_assert(
    kOverflowLightingDispatchArgsOffsetBytes + sizeof(VoxelIndirectDispatchParams) <=
    kPerAxisCellIndirectStrideBytes
);
// Threads per per-axis compute workgroup. c_per_axis_cell_finalize sets numGroups
// to a capped 2-D grid of divCeil(occupiedCount, kPerAxisCellComputeTile)
// workgroups; each consumer kernel recovers its flat list index as
// (groupId.x + groupId.y*numGroupsX)*tile + localInvocationIndex. This value has
// no compile-time tie to the shaders — it must stay 16*16 to match the
// local_size_x/y = 16 declared independently in each of the six consumer
// kernels' GLSL + Metal twins (c_compute_voxel_ao, c_compute_sun_shadow,
// c_lighting_to_trixel, c_fog_to_trixel, c_resolve_per_axis_screen_depth,
// c_trixel_glitch_per_axis_mark). Changing any one kernel's group size without
// updating this constant AND the other eleven files silently misaligns the
// cell recovery (skipped or duplicated cells, no compiler/runtime diagnostic).
constexpr std::uint32_t kPerAxisCellComputeTile = 256;

// TODO: Future culling optimization constants
// Chunk-level frustum culling: voxel pool is partitioned into chunks of
// this size. A CPU-side visibility pass writes a per-chunk mask that the
// voxel-to-trixel shaders check for early-out.
constexpr int kVoxelChunkSize = 256;

} // namespace IRRender

#endif /* IR_RENDER_TYPES_H */
