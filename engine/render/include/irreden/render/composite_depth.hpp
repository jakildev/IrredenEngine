#ifndef COMPOSITE_DEPTH_H
#define COMPOSITE_DEPTH_H

#include <irreden/ir_constants.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/render/render_modes.hpp>

namespace IRRender {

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
    IRMath::ivec2 pixel_{-1, -1};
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
    IRMath::vec3 worldPosition, float visualYaw, int depthUnits, TrixelSampleLayout layout
) {
    if (layout == TrixelSampleLayout::SOURCE_FACES) {
        // Quantize continuous geometry only after converting to framebuffer depth units.
        return IRMath::pos3DtoDistanceYawed(
            worldPosition * static_cast<float>(depthUnits),
            visualYaw
        );
    }
    return IRMath::pos3DtoDistanceYawed(
               IRMath::vec3(IRMath::roundVec3HalfUp(worldPosition)),
               visualYaw
           ) *
           depthUnits;
}

/// Hitbox anchor depth in the same integer iso bins as framebuffer hover readback.
/// Bounds picking remains an anchor approximation, not a per-fragment surface query.
inline int pickIsoDepthForWorldPosition(
    IRMath::vec3 worldPosition,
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
inline IRMath::ivec2 framebufferCenterPixel(IRMath::ivec2 resolution) {
    return IRMath::ivec2(resolution.x / 2, resolution.y - 1 - resolution.y / 2);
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

} // namespace IRRender

#endif /* COMPOSITE_DEPTH_H */
