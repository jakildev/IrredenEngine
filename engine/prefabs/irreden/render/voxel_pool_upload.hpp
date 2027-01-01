#ifndef VOXEL_POOL_UPLOAD_H
#define VOXEL_POOL_UPLOAD_H

#include <irreden/ir_entity.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_profile.hpp>
#include <irreden/render/buffer.hpp>
#include <irreden/render/gpu_stage_timing.hpp>
#include <irreden/render/ir_render_types.hpp>
#include <irreden/render/voxel_pool_allocation.hpp>
#include <irreden/voxel/components/component_voxel_pool.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace IRSystem {

// One mask build's work. `tested_` counts bounds compared with the viewport,
// which a build that rejects chunks in groups keeps below `total_`.
struct ChunkGateCounts {
    std::uint32_t admitted_ = 0;
    std::uint32_t tested_ = 0;
    std::uint32_t total_ = 0;
};

// Writes one word per pool chunk into @p mask, reusing its capacity: 1 where
// the chunk's bound overlaps @p viewport, else 0.
inline ChunkGateCounts buildChunkVisibilityMask(
    IRComponents::C_VoxelPool &pool,
    IRMath::IsoBounds2D viewport,
    IRMath::CardinalIndex cardinalIndex,
    bool useContinuousYaw,
    float visualYaw,
    const IRMath::OrthographicViewBasis *spatialView,
    std::vector<std::uint32_t> &mask
) {
    pool.rebuildChunkBounds(cardinalIndex, useContinuousYaw, visualYaw, spatialView);
    const int chunkCount = pool.getChunkCount();
    mask.assign(chunkCount, 0);

    const auto &bounds = pool.getChunkBounds();
    ChunkGateCounts counts;
    counts.total_ = static_cast<std::uint32_t>(chunkCount);
    for (int c = 0; c < chunkCount; ++c) {
        const auto &cb = bounds[c];
        ++counts.tested_;
        if (viewport.overlapsAABB(cb.isoMin_, cb.isoMax_)) {
            mask[c] = 1;
            ++counts.admitted_;
        }
    }
    return counts;
}

// The returned mask is a per-thread buffer the next call overwrites.
inline const std::vector<std::uint32_t> &buildChunkVisibilityMask(
    IRComponents::C_VoxelPool &pool,
    IRMath::IsoBounds2D viewport,
    IRMath::CardinalIndex cardinalIndex,
    bool useContinuousYaw,
    float visualYaw,
    const IRMath::OrthographicViewBasis *spatialView,
    std::uint32_t &admittedChunkCount
) {
    static thread_local std::vector<std::uint32_t> mask;
    const ChunkGateCounts counts = buildChunkVisibilityMask(
        pool,
        viewport,
        cardinalIndex,
        useContinuousYaw,
        visualYaw,
        spatialView,
        mask
    );
    admittedChunkCount = counts.admitted_;
    return mask;
}

inline const std::vector<std::uint32_t> &buildChunkVisibilityMask(
    IRComponents::C_VoxelPool &pool,
    IRMath::IsoBounds2D viewport,
    IRMath::CardinalIndex cardinalIndex = IRMath::CardinalIndex::k0,
    bool useContinuousYaw = false,
    float visualYaw = 0.0f,
    const IRMath::OrthographicViewBasis *spatialView = nullptr
) {
    std::uint32_t ignoredAdmittedChunkCount = 0;
    return buildChunkVisibilityMask(
        pool,
        viewport,
        cardinalIndex,
        useContinuousYaw,
        visualYaw,
        spatialView,
        ignoredAdmittedChunkCount
    );
}

// Every pool canvas rasters through the one entity-id buffer, so a pool whose
// ids are unchanged still re-uploads when another canvas wrote the buffer
// since this one did (@p bufferHoldsPool false).
inline void syncEntityIds(
    IRComponents::C_VoxelPool &pool,
    int liveCount,
    IRRender::Buffer *entityIdBuf,
    bool bufferHoldsPool
) {
    if (bufferHoldsPool && !pool.isEntityIdsDirty()) {
        return;
    }
    entityIdBuf->subData(0, liveCount * sizeof(IREntity::EntityId), pool.getEntityIds().data());
    pool.clearEntityIdsDirty();
}

namespace detail {

inline IRRender::BufferUploadRange positionUploadRange(
    const std::vector<IRRender::VoxelGpuPosition> &globals, size_t start, size_t end
) {
    constexpr size_t kStride = sizeof(IRRender::VoxelGpuPosition);
    IR_ASSERT(
        end <= globals.size(),
        "position upload range end {} exceeds globals.size() {}",
        end,
        globals.size()
    );
    return {static_cast<std::ptrdiff_t>(start * kStride), (end - start) * kStride, &globals[start]};
}

// One `subDataRanges` per logical flush lets the backend select bounded blits
// or one scatter without exposing GPU-owned gaps to the CPU mirror.
inline void
submitPositionRanges(IRRender::Buffer *buf, std::vector<IRRender::BufferUploadRange> &ranges) {
    if (!ranges.empty()) {
        const IRRender::RenderDeviceStats before = IRRender::device()->deviceStats();
        buf->subDataRanges(ranges);
        const IRRender::RenderDeviceStats after = IRRender::device()->deviceStats();
        std::uint64_t bytes = 0;
        for (const IRRender::BufferUploadRange &range : ranges) {
            bytes += range.size_;
        }
        IRRender::RenderRunWitness &witness = IRRender::renderRunWitness();
        witness.framePositionBytes_ += bytes;
        if (before.supported_ && after.supported_) {
            witness.positionCopiesSupported_ = true;
            witness.framePositionCopies_ +=
                after.bufferWrites_.stagedGpuCopies_ - before.bufferWrites_.stagedGpuCopies_;
        }
    }
    ranges.clear();
}

} // namespace detail

// CPU uploads must leave GPU-transform-owned slots intact, including full-pool
// fallback uploads after a canvas switch or queue saturation. `scratch` is
// caller-owned so its capacity persists across frames.
inline void flushStaticPositionRanges(
    IRComponents::C_VoxelPool &pool,
    IRRender::Buffer *buf,
    int liveCount,
    std::vector<IRRender::BufferUploadRange> &scratch
) {
    const auto &globals = pool.getPositionGlobals();
    const auto &indices = pool.getTransformIndices();
    const int n = IRMath::min(liveCount, static_cast<int>(indices.size()));

    scratch.clear();
    int runStart = -1;
    for (int i = 0; i <= n; ++i) {
        const bool isStatic = (i < n) && (indices[i] == IRRender::kVoxelTransformStatic);
        if (isStatic) {
            if (runStart < 0)
                runStart = i;
        } else if (runStart >= 0) {
            scratch.push_back(detail::positionUploadRange(globals, runStart, i));
            runStart = -1;
        }
    }
    detail::submitPositionRanges(buf, scratch);
}

// Drain `pool.getPendingPositionRanges()` to the position SSBO as one batched
// upload of its contiguous runs: coalesce in place, then emit one upload
// range per run. Gaps between runs are never uploaded: they may hold
// GPU-transform-owned slots. Empty list is a fast-path no-op so a static voxel
// scene pays zero bytes/frame.
inline void flushPendingPositionRanges(
    IRComponents::C_VoxelPool &pool,
    IRRender::Buffer *buf,
    std::vector<IRRender::BufferUploadRange> &scratch
) {
    auto &ranges = pool.getPendingPositionRanges();
    if (ranges.empty()) {
        return;
    }
    const auto &globals = pool.getPositionGlobals();

    // Saturation discards later notifications, so revisit all CPU-owned slots.
    // GPU-owned positions have already been produced by the transform prepass.
    if (pool.positionRangesSaturated()) {
        flushStaticPositionRanges(pool, buf, pool.getLiveVoxelCount(), scratch);
        pool.clearPendingPositionRanges();
        return;
    }

    pool.coalescePendingPositionRanges();
    scratch.clear();
    for (const auto &[start, count] : ranges) {
        scratch.push_back(detail::positionUploadRange(globals, start, start + count));
    }
    detail::submitPositionRanges(buf, scratch);

    pool.clearPendingPositionRanges();
}

// The pool's record and active-mask uploads (bindings 6 and 8). Both GPU
// buffers are shared by every pool canvas, so a queued range is valid only
// while the buffer still holds this pool's last upload; otherwise, and when
// the queue saturated, the whole live prefix is uploaded.
struct PoolUploadTarget {
    IRRender::Buffer *buffer_ = nullptr;
    bool bufferHoldsPool_ = false;
};

namespace detail {

using PendingRanges = std::vector<std::pair<std::size_t, std::size_t>>;

// Upper bound on the runs one pool upload submits. GL issues one
// glBufferSubData per run and a Metal orphan blits each gap, so thousands of
// scattered slots cost more as runs than as one longer copy.
constexpr std::size_t kMaxPoolUploadRuns = 256;

using IRComponents::detail::coalesceRanges;

// First element of [0, liveCount) whose bytes differ between @p live and
// @p uploaded outside the sorted, coalesced @p queued ranges. Elements past
// `uploaded.size()` were never uploaded and are skipped.
template <typename T>
std::optional<std::size_t> firstUnqueuedChange(
    std::span<const T> live, std::span<const T> uploaded, const PendingRanges &queued
) {
    const std::size_t limit = IRMath::min(live.size(), uploaded.size());
    std::size_t next = 0;
    auto scanGap = [&](std::size_t end) -> std::optional<std::size_t> {
        end = IRMath::min(end, limit);
        if (next < end &&
            std::memcmp(live.data() + next, uploaded.data() + next, (end - next) * sizeof(T)) !=
                0) {
            for (std::size_t i = next; i < end; ++i) {
                if (std::memcmp(&live[i], &uploaded[i], sizeof(T)) != 0) {
                    return i;
                }
            }
        }
        return std::nullopt;
    };
    for (const auto &[start, count] : queued) {
        if (auto slot = scanGap(start)) {
            return slot;
        }
        next = IRMath::max(next, start + count);
    }
    return scanGap(limit);
}

} // namespace detail

// The gap merge for an upload over @p limit elements: every gap left is longer
// than `limit / kMaxPoolUploadRuns`, so at most kMaxPoolUploadRuns + 1 runs
// remain, and their union never exceeds the prefix.
namespace detail {
inline void coalesceUploadRuns(PendingRanges &ranges, std::size_t limit) {
    coalesceRanges(ranges, limit, limit / kMaxPoolUploadRuns);
}
} // namespace detail

// Drain @p pending to @p target as one batched upload of its coalesced runs
// over the first @p liveCount elements of @p source, or upload the whole
// prefix when the target does not hold this pool or the queue saturated.
// Returns the bytes uploaded. With @p uploadedCopy non-null (assert builds)
// the copy mirrors what the buffer holds and takes every uploaded byte; with
// @p audit also set, a range flush first fails, naming the element, if a
// byte outside every queued range differs from the copy — a write nobody
// queued. The audit never decides what is uploaded.
template <typename T>
std::size_t flushPendingPoolUploads(
    detail::PendingRanges &pending,
    const std::vector<T> &source,
    std::size_t liveCount,
    PoolUploadTarget target,
    std::vector<IRRender::BufferUploadRange> &scratch,
    std::vector<T> *uploadedCopy,
    [[maybe_unused]] bool audit,
    [[maybe_unused]] const char *bufferName
) {
    liveCount = IRMath::min(liveCount, source.size());
    const bool wholePrefix =
        !target.bufferHoldsPool_ ||
        pending.size() >= IRComponents::C_VoxelPool::pendingUploadRangeLimit(source.size());
    if (wholePrefix) {
        pending.assign(1, {0, liveCount});
    }
#ifndef IR_RELEASE
    if (uploadedCopy != nullptr && audit && !wholePrefix) {
        detail::PendingRanges queued = pending;
        detail::coalesceRanges(queued, liveCount, 0);
        const std::optional<std::size_t> unqueued = detail::firstUnqueuedChange<T>(
            std::span<const T>(source.data(), liveCount),
            std::span<const T>(*uploadedCopy),
            queued
        );
        IR_ASSERT(
            !unqueued.has_value(),
            "{} upload audit: element {} changed since its last upload without a queued "
            "range — its writer must notify the pool "
            "(IRComponents::C_VoxelPool::markRecordsChanged / "
            "queueRecordRange, or a pool mask mutator)",
            bufferName,
            unqueued.value_or(0)
        );
    }
#endif
    detail::coalesceUploadRuns(pending, liveCount);
    if (uploadedCopy != nullptr) {
        if (wholePrefix) {
            uploadedCopy->assign(source.begin(), source.begin() + liveCount);
        } else {
            uploadedCopy->resize(IRMath::max(uploadedCopy->size(), liveCount));
            for (const auto &[start, count] : pending) {
                std::copy_n(source.begin() + start, count, uploadedCopy->begin() + start);
            }
        }
    }
    if (pending.empty()) {
        return 0;
    }
    scratch.clear();
    std::size_t bytes = 0;
    for (const auto &[start, count] : pending) {
        scratch.push_back(
            {static_cast<std::ptrdiff_t>(start * sizeof(T)), count * sizeof(T), &source[start]}
        );
        bytes += count * sizeof(T);
    }
    target.buffer_->subDataRanges(scratch);
    scratch.clear();
    pending.clear();
    return bytes;
}

// Recompute the pool's cardinal-store tie-possibility signal from the
// CPU position mirror. Called on frames whose CPU upload changed binding 5
// (pending ranges flushed, or a canvas-switch re-seed) — one walk of the live
// prefix, comparable to the upload's own walk; static scenes scan once at
// seed. TRUE, early-exit, when any ACTIVE voxel:
//   - is GPU-transformed (its world position is authored GPU-side by
//     UPDATE_VOXEL_POSITIONS_GPU and generically fractional — the CPU mirror
//     cannot judge it, so tie-possible is the safe direction), or
//   - sits off the integer lattice by more than the
//     snapNearIntegerVoxelPosition epsilon (1e-4, ir_iso_common) on any
//     component, or
//   - (all-integer fallback) shares its IRMath::roundHalfUp cell with another
//     active voxel — the pure-integer collision case the fract scan cannot
//     see. Detected via a sort of packed cell keys in @p cellScratch (caller-
//     owned, capacity reused across frames — no per-tick allocation after the
//     first high-water mark).
// The dup scan rounds like the shader: IRMath::roundHalfUp, never std::round —
// half-integer ties must land in the same cell on both sides (CPU↔GPU
// handshake contract in ir_math.hpp).
inline void recomputeStoreTiesPossible(
    IRComponents::C_VoxelPool &pool, int liveCount, std::vector<std::uint64_t> &cellScratch
) {
    constexpr float kLatticeEpsilon = 1e-4f;
    const auto &globals = pool.getPositionGlobals();
    const auto &indices = pool.getTransformIndices();
    const auto &activeMask = pool.getActiveMask();
    const int n = IRMath::min(
        liveCount,
        IRMath::min(static_cast<int>(globals.size()), static_cast<int>(indices.size()))
    );

    cellScratch.clear();
    for (int i = 0; i < n; ++i) {
        const std::size_t word = static_cast<std::size_t>(i) / IRComponents::kVoxelActiveMaskBits;
        const std::size_t bit = static_cast<std::size_t>(i) % IRComponents::kVoxelActiveMaskBits;
        if (word >= activeMask.size() || (activeMask[word] & (1u << bit)) == 0u) {
            continue;
        }
        if (indices[i] != IRRender::kVoxelTransformStatic) {
            pool.storeTiesPossible_ = true;
            return;
        }
        const IRMath::vec3 pos = globals[i].pos_;
        const IRMath::ivec3 cell = IRMath::roundVec3HalfUp(pos);
        if (IRMath::abs(pos.x - static_cast<float>(cell.x)) > kLatticeEpsilon ||
            IRMath::abs(pos.y - static_cast<float>(cell.y)) > kLatticeEpsilon ||
            IRMath::abs(pos.z - static_cast<float>(cell.z)) > kLatticeEpsilon) {
            pool.storeTiesPossible_ = true;
            return;
        }
        // 21 bits per axis, offset-biased — covers ±1M cells, far beyond any
        // pool extent; equal keys <=> equal cells within that range.
        cellScratch.push_back(
            (static_cast<std::uint64_t>(static_cast<std::uint32_t>(cell.x + 0x100000) & 0x1FFFFFu)
             << 42) |
            (static_cast<std::uint64_t>(static_cast<std::uint32_t>(cell.y + 0x100000) & 0x1FFFFFu)
             << 21) |
            static_cast<std::uint64_t>(static_cast<std::uint32_t>(cell.z + 0x100000) & 0x1FFFFFu)
        );
    }
    std::sort(cellScratch.begin(), cellScratch.end());
    pool.storeTiesPossible_ =
        std::adjacent_find(cellScratch.begin(), cellScratch.end()) != cellScratch.end();
}

} // namespace IRSystem

#endif /* VOXEL_POOL_UPLOAD_H */
