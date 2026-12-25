#ifndef ENTITY_ID_CARRIER_H
#define ENTITY_ID_CARRIER_H

#include <irreden/ir_math.hpp>
#include <irreden/render/composite_depth.hpp>
#include <cstdint>

namespace IRRender {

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
// Cardinal voxel samples whose source cell lies on the integer world lattice.
constexpr std::uint32_t kEntityIdCardinalVoxelLatticeMaskInHighWord = 1u << 17;
constexpr std::uint32_t kEntityIdHighWordMask =
    ~(kEntityIdPriorityMaskInHighWord | kEntityIdCutFaceMaskInHighWord |
      kEntityIdFogBodyMaskInHighWord | kEntityIdFogBodyFactorMaskInHighWord |
      kEntityIdAnalyticSurfaceMaskInHighWord | kEntityIdCardinalVoxelMaskInHighWord |
      kEntityIdCardinalVoxelLatticeMaskInHighWord);
static_assert(
    ((kEntityIdCardinalVoxelMaskInHighWord | kEntityIdCardinalVoxelLatticeMaskInHighWord) &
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
inline std::uint64_t decodeCarrierEntityId(IRMath::uvec2 packed) {
    return static_cast<std::uint64_t>(packed.x) |
           (static_cast<std::uint64_t>(packed.y & kEntityIdHighWordMask) << 32);
}
inline std::uint32_t decodeCarrierPriority(IRMath::uvec2 packed) {
    return (packed.y >> kEntityIdPriorityShiftInHighWord) & ((1u << kEntityIdPriorityBits) - 1u);
}
inline bool decodeCarrierCardinalVoxel(IRMath::uvec2 packed) {
    return (packed.y & kEntityIdCardinalVoxelMaskInHighWord) != 0u;
}
inline bool decodeCarrierCardinalVoxelLattice(IRMath::uvec2 packed) {
    return (packed.y & kEntityIdCardinalVoxelLatticeMaskInHighWord) != 0u;
}
inline bool decodeCarrierFogBody(IRMath::uvec2 packed) {
    return (packed.y & kEntityIdFogBodyMaskInHighWord) != 0u;
}
// The BODY reveal factor in 0..255; meaningful only when decodeCarrierFogBody.
// Mirror of the .glsl/.metal `decodeFogBodyFactor`.
inline std::uint32_t decodeFogBodyFactor(IRMath::uvec2 packed) {
    return (packed.y >> kEntityIdFogBodyFactorShiftInHighWord) & 0xFFu;
}

} // namespace IRRender

#endif /* ENTITY_ID_CARRIER_H */
