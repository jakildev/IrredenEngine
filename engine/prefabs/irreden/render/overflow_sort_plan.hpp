#ifndef OVERFLOW_SORT_PLAN_H
#define OVERFLOW_SORT_PLAN_H

#include <irreden/ir_math.hpp>
#include <irreden/ir_platform.hpp>
#include <irreden/render/components/component_per_axis_trixel_canvases.hpp>

#include <cstddef>
#include <cstdint>

namespace IRSystem {

namespace detail {

constexpr std::size_t kOverflowSortArgsBytes =
    static_cast<std::size_t>(IRComponents::C_PerAxisTrixelCanvases::kOverflowSortCommandCount) *
    IRComponents::C_PerAxisTrixelCanvases::kOverflowSortCommandUints * sizeof(std::uint32_t);

inline std::uint32_t overflowSortEntryBound(
    std::uint32_t admittedChunkCount, std::uint32_t liveVoxelCount, std::uint32_t capacity
) {
    const std::uint64_t admittedVoxelSlots = IRMath::min(
        static_cast<std::uint64_t>(liveVoxelCount),
        static_cast<std::uint64_t>(admittedChunkCount) * IRRender::kVoxelChunkSize
    );
    const std::uint64_t entryBound =
        admittedVoxelSlots * IRComponents::C_PerAxisTrixelCanvases::kAxisCount;
    return static_cast<std::uint32_t>(
        IRMath::min(static_cast<std::uint64_t>(capacity), entryBound)
    );
}

inline std::uint32_t overflowSortDispatchSpan(std::uint32_t entryBound, std::uint32_t capacity) {
    constexpr std::uint32_t kBlock =
        1u << IRComponents::C_PerAxisTrixelCanvases::kOverflowSortBlockBits;
    return IRMath::min(capacity, IRMath::max(kBlock, IRMath::nextPowerOfTwo(entryBound)));
}

template <typename Callback>
inline void forEachOverflowSortMergeStep(std::uint32_t dispatchSpan, Callback &&callback) {
    constexpr std::uint32_t kBlockBits =
        IRComponents::C_PerAxisTrixelCanvases::kOverflowSortBlockBits;
    constexpr std::uint32_t kBlock = 1u << kBlockBits;
    std::uint32_t stageBits = kBlockBits + 1;
    for (std::uint32_t k = kBlock * 2; k <= dispatchSpan; k <<= 1, ++stageBits) {
        for (std::uint32_t remaining = stageBits; remaining > 0;) {
            const std::uint32_t width = IRMath::min(remaining, kBlockBits);
            callback(k, remaining - width, remaining - 1, stageBits - kBlockBits + 1);
            remaining -= width;
        }
    }
}

// The complete sort step list as (mode, k, pLo, pHi, commandIndex): argument
// preparation (mode 3, a direct dispatch), fill, local sort, then every merge
// step, each dispatched indirectly from the commands mode 3 wrote.
//
// The sort is complete when the sequence ends, on every backend; no consumer
// may rely on a later clear or dispatch to finish it. OpenGL appends a direct
// mode-3 dispatch as the last step for that reason. NVIDIA GL defers an
// indirect compute dispatch whose argument buffer the dispatching program
// writes until either that program dispatches again or
// glClearNamedBufferSubData clears that same buffer. A clear of another
// buffer, glFinish, a readback, and other programs' dispatches do not release
// it. A direct dispatch is not itself deferred, and mode 3 is idempotent here:
// it rewrites the same grids from the live count, which the network never
// changes. It must stay last.
template <typename Callback>
inline void forEachOverflowSortStep(std::uint32_t dispatchSpan, Callback &&callback) {
    callback(3, 0u, 0u, 0u, 0u);
    callback(0, 0u, 0u, 0u, 0u);
    callback(1, 0u, 0u, 0u, 1u);
    forEachOverflowSortMergeStep(
        dispatchSpan,
        [&](std::uint32_t k, std::uint32_t pLo, std::uint32_t pHi, std::uint32_t commandIndex) {
            callback(2, k, pLo, pHi, commandIndex);
        }
    );
    if constexpr (IRPlatform::kIsOpenGL)
        callback(3, 0u, 0u, 0u, 0u);
}

} // namespace detail

} // namespace IRSystem

#endif /* OVERFLOW_SORT_PLAN_H */
