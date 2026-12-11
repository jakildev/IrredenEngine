#ifndef SPATIAL_CELL_H
#define SPATIAL_CELL_H

#include <irreden/ir_math.hpp>

#include <cstdint>

namespace IRPrefab::Spatial::detail {

// Distinct coordinates in the signed 21-bit range have distinct keys.
// Coordinates outside it fold into the same buckets; exact geometry tests
// still reject false candidates.
constexpr std::int64_t cellKey(IRMath::ivec3 cell) {
    constexpr std::int64_t kBitsPerAxis = 21;
    constexpr std::int64_t kMask = (static_cast<std::int64_t>(1) << kBitsPerAxis) - 1;
    return (static_cast<std::int64_t>(cell.x) & kMask) |
           ((static_cast<std::int64_t>(cell.y) & kMask) << kBitsPerAxis) |
           ((static_cast<std::int64_t>(cell.z) & kMask) << (2 * kBitsPerAxis));
}

} // namespace IRPrefab::Spatial::detail

#endif /* SPATIAL_CELL_H */
