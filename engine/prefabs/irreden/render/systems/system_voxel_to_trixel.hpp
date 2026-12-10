#ifndef SYSTEM_VOXEL_TO_TRIXEL_H
#define SYSTEM_VOXEL_TO_TRIXEL_H

#include <irreden/ir_render.hpp>
#include <irreden/ir_profile.hpp>
#include <irreden/profile/scope_timer.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_constants.hpp>
#include <irreden/ir_entity.hpp>
#include <irreden/ir_platform.hpp>

#include <irreden/common/components/component_tags_all.hpp>
#include <irreden/common/components/component_position_2d.hpp>
#include <irreden/render/components/component_camera_position_2d_iso.hpp>
#include <irreden/render/voxel_pool_allocation.hpp>
#include <irreden/voxel/components/component_voxel.hpp>
#include <irreden/voxel/components/component_voxel_pool.hpp>
#include <irreden/render/components/component_canvas_local_rotation.hpp>
#include <irreden/render/components/component_triangle_canvas_textures.hpp>
#include <irreden/render/components/component_triangle_canvas_background.hpp>
#include <irreden/render/canvas_clear.hpp>
#include <irreden/render/cull_viewport_state.hpp>
#include <irreden/render/canvas_coverage.hpp>
#include <irreden/render/distance_hiz.hpp>
#include <irreden/render/sun_shadow_constants.hpp>
#include <irreden/render/camera.hpp>
#include <irreden/render/per_axis_canvas.hpp>
#include <irreden/render/detached_revoxelize.hpp>
#include <irreden/render/shapes_2d.hpp>
#include <irreden/render/voxel_dispatch_grid.hpp>
#include <irreden/render/voxel_frame_data.hpp>
#include <irreden/render/systems/system_bake_sun_shadow_map.hpp>
#include <irreden/render/components/component_per_axis_trixel_canvases.hpp>
#include <irreden/render/components/component_glitch_subject.hpp>
#include <irreden/render/components/component_detached_revoxelize_buffer.hpp>
#include <irreden/render/components/component_canvas_fog_of_war.hpp>
#include <irreden/render/fog_line_of_sight.hpp>
#include <irreden/render/fog_of_war.hpp>
#include <irreden/render/gpu_readback_ring.hpp>

#include <irreden/render/gpu_stage_timing.hpp>
#include <irreden/render/gpu_stage_timing_observer.hpp>
#include <irreden/render/gpu_substage_timing.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <optional>
#include <span>
#include <unordered_set>
#include <utility>
#include <vector>

using namespace IRComponents;
using namespace IRMath;
using namespace IRRender;

namespace IRSystem {

namespace detail {

constexpr std::size_t kOverflowSortArgsBytes =
    static_cast<std::size_t>(C_PerAxisTrixelCanvases::kOverflowSortCommandCount) *
    C_PerAxisTrixelCanvases::kOverflowSortCommandUints * sizeof(std::uint32_t);

inline std::uint32_t overflowSortEntryBound(
    std::uint32_t admittedChunkCount, std::uint32_t liveVoxelCount, std::uint32_t capacity
) {
    const std::uint64_t admittedVoxelSlots = IRMath::min(
        static_cast<std::uint64_t>(liveVoxelCount),
        static_cast<std::uint64_t>(admittedChunkCount) * IRRender::kVoxelChunkSize
    );
    const std::uint64_t entryBound = admittedVoxelSlots * C_PerAxisTrixelCanvases::kAxisCount;
    return static_cast<std::uint32_t>(
        IRMath::min(static_cast<std::uint64_t>(capacity), entryBound)
    );
}

inline std::uint32_t overflowSortDispatchSpan(std::uint32_t entryBound, std::uint32_t capacity) {
    constexpr std::uint32_t kBlock = 1u << C_PerAxisTrixelCanvases::kOverflowSortBlockBits;
    return IRMath::min(capacity, IRMath::max(kBlock, IRMath::nextPowerOfTwo(entryBound)));
}

template <typename Callback>
inline void forEachOverflowSortMergeStep(std::uint32_t dispatchSpan, Callback &&callback) {
    constexpr std::uint32_t kBlockBits = C_PerAxisTrixelCanvases::kOverflowSortBlockBits;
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

inline const std::vector<std::uint32_t> &buildChunkVisibilityMask(
    C_VoxelPool &pool,
    IsoBounds2D viewport,
    CardinalIndex cardinalIndex,
    bool useContinuousYaw,
    float visualYaw,
    const IRMath::OrthographicViewBasis *spatialView,
    std::uint32_t &admittedChunkCount
) {
    static thread_local std::vector<std::uint32_t> mask;
    pool.rebuildChunkBounds(cardinalIndex, useContinuousYaw, visualYaw, spatialView);
    int chunkCount = pool.getChunkCount();
    mask.assign(chunkCount, 0);

    auto &bounds = pool.getChunkBounds();
    std::uint32_t admitted = 0;
    for (int c = 0; c < chunkCount; ++c) {
        const auto &cb = bounds[c];
        if (viewport.overlapsAABB(cb.isoMin_, cb.isoMax_)) {
            mask[c] = 1;
            ++admitted;
        }
    }
    admittedChunkCount = admitted;
    return mask;
}

inline const std::vector<std::uint32_t> &buildChunkVisibilityMask(
    C_VoxelPool &pool,
    IsoBounds2D viewport,
    CardinalIndex cardinalIndex = CardinalIndex::k0,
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

// `buildVoxelFrameData` now lives in `<irreden/render/voxel_frame_data.hpp>`
// (shared with COMPUTE_VOXEL_AO + LIGHTING_TO_TRIXEL, which re-author the
// iterating canvas's frame data per dispatch for re-voxelized canvases).

// Every pool canvas rasters through the one entity-id buffer, so a pool whose
// ids are unchanged still re-uploads when another canvas wrote the buffer
// since this one did (@p bufferHoldsPool false).
inline void
syncEntityIds(C_VoxelPool &pool, int liveCount, Buffer *entityIdBuf, bool bufferHoldsPool) {
    if (bufferHoldsPool && !pool.isEntityIdsDirty()) {
        return;
    }
    entityIdBuf->subData(0, liveCount * sizeof(IREntity::EntityId), pool.getEntityIds().data());
    pool.clearEntityIdsDirty();
}

namespace detail {

inline BufferUploadRange positionUploadRange(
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

// One `subDataRanges` per logical flush: Metal encodes one staged copy into an
// encoded buffer per call, so a call per run costs a blit encoder each.
inline void submitPositionRanges(Buffer *buf, std::vector<BufferUploadRange> &ranges) {
    if (!ranges.empty()) {
        buf->subDataRanges(ranges);
        std::uint64_t bytes = 0;
        for (const BufferUploadRange &range : ranges) {
            bytes += range.size_;
        }
        renderRunWitness().framePositionBytes_ += bytes;
    }
    ranges.clear();
}

} // namespace detail

// CPU uploads must leave GPU-transform-owned slots intact, including full-pool
// fallback uploads after a canvas switch or queue saturation. `scratch` is
// caller-owned so its capacity persists across frames.
inline void flushStaticPositionRanges(
    C_VoxelPool &pool, Buffer *buf, int liveCount, std::vector<BufferUploadRange> &scratch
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
    C_VoxelPool &pool, Buffer *buf, std::vector<BufferUploadRange> &scratch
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
    Buffer *buffer_ = nullptr;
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
    std::vector<BufferUploadRange> &scratch,
    std::vector<T> *uploadedCopy,
    [[maybe_unused]] bool audit,
    [[maybe_unused]] const char *bufferName
) {
    liveCount = IRMath::min(liveCount, source.size());
    const bool wholePrefix =
        !target.bufferHoldsPool_ || pending.size() >= C_VoxelPool::kMaxPendingUploadRanges;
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
            "range — its writer must notify the pool (C_VoxelPool::markRecordsChanged / "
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
    C_VoxelPool &pool, int liveCount, std::vector<std::uint64_t> &cellScratch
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
        const std::size_t word = static_cast<std::size_t>(i) / kVoxelActiveMaskBits;
        const std::size_t bit = static_cast<std::size_t>(i) % kVoxelActiveMaskBits;
        if (word >= activeMask.size() || (activeMask[word] & (1u << bit)) == 0u) {
            continue;
        }
        if (indices[i] != IRRender::kVoxelTransformStatic) {
            pool.storeTiesPossible_ = true;
            return;
        }
        const vec3 pos = globals[i].pos_;
        const ivec3 cell = IRMath::roundVec3HalfUp(pos);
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

// Mirrors `kMaxHiZMipLevels` in c_chunk_occlusion_cull.{glsl,metal}; CPU
// binds [0, mipCount) to real levels and fills the surplus with the coarsest.
constexpr int kChunkOcclusionMaxHiZLevels = 12;

// Per-chunk Hi-Z occlusion query. Mirrors `ChunkQuery` in
// c_chunk_occlusion_cull.{glsl,metal} (std430, 32 B). Record 0 of the upload is
// a header: `pixelMin_` carries (chunkCount, mipCount).
struct ChunkOcclusionQuery {
    ivec2 pixelMin_{0, 0};
    ivec2 pixelMax_{0, 0};
    std::int32_t encodedNearest_ = 0;
    std::int32_t eligible_ = 0;
    std::int32_t pad0_ = 0;
    std::int32_t pad1_ = 0;
};
static_assert(
    sizeof(ChunkOcclusionQuery) == 32, "ChunkOcclusionQuery must match the std430 ChunkQuery stride"
);

template <> struct System<VOXEL_TO_TRIXEL_STAGE_1> {
    System<BAKE_SUN_SHADOW_MAP> *voxelFaceBaker_ = nullptr;
    ShaderProgram *compactProgram_ = nullptr;
    ShaderProgram *currentHiZProgram_ = nullptr;
    // Fog-ceiling compile-time specialization of the compact
    // (IR_FOG_CEILING_PASS 1), dispatched in place of compactProgram_ only
    // for a canvas whose own fog window has a ceiling-enabled source live.
    ShaderProgram *compactCeilingProgram_ = nullptr;
    ShaderProgram *stage1Program_ = nullptr;
    // Feeder-pass compile-time specialization
    // of stage 1 (IR_FEEDER_PASS 1) — a second compiled program dispatched for
    // the off-screen shadow feeders (struct 1), so the visible stage-1 program
    // carries none of the feeder branches (no runtime predication tax).
    ShaderProgram *stage1FeederProgram_ = nullptr;
    // The per-axis list walks: IR_PER_AXIS_PASS 1 specializations of the stage
    // bodies, one invocation per list entry, selected per pass by program — the
    // store, the winner election, the colour pass, and the overflow append,
    // which keeps a cardinal-store loser unless the occluder pyramid proves its
    // footprint hidden.
    ShaderProgram *perAxisStoreProgram_ = nullptr;
    ShaderProgram *perAxisWinnerResolveProgram_ = nullptr;
    ShaderProgram *perAxisColorProgram_ = nullptr;
    ShaderProgram *overflowAppendProgram_ = nullptr;
    // Reduces the occluder prepass's depth to the pyramid the append reads.
    ShaderProgram *occluderReduceProgram_ = nullptr;
    // TRIXEL_TO_FRAMEBUFFER's scatter program, quad and frame-data buffer, and
    // the main framebuffer: the occluder prepass draws the cell-path faces with
    // exactly what the composite will draw them with. Resolved in beginTick on
    // a frame that can reject; null when that system is not registered.
    ShaderProgram *scatterProgram_ = nullptr;
    VAO *quadVao_ = nullptr;
    Buffer *scatterFrameBuf_ = nullptr;
    C_TrixelCanvasFramebuffer *mainFramebuffer_ = nullptr;
    // Set, the append keeps every cardinal-store loser in the lane and runs
    // no occluder test. IR_PERAXIS_OVERFLOW_REJECT_DISABLE in the environment
    // sets it at construction;
    // IRPrefab::PerAxisCanvas::setOverflowRejectionEnabled writes it later.
    bool overflowRejectionDisabled_ = std::getenv("IR_PERAXIS_OVERFLOW_REJECT_DISABLE") != nullptr;
    // Whether this frame's append tests against an occluder prepass. Resolved
    // in beginTick.
    bool overflowRejectionReady_ = false;
    bool overflowRejectionVerdictLogged_ = false;
    // Canonical-orders the overflow entry list between
    // the overflow append and the overflow indirect draw (rotating frames only).
    ShaderProgram *overflowSortProgram_ = nullptr;
    ShaderProgram *stage2Program_ = nullptr;
    // Equal-depth elections serve displaced-cell pools and projected source-face
    // canvases. Integer lattice pools retain the default two raster passes.
    ShaderProgram *stage1WinnerResolveProgram_ = nullptr;
    ShaderProgram *stage2WinnerProgram_ = nullptr;
    // Shared across single-canvas elections; grows to the largest canvas pixel
    // count. Per-axis winner storage has a separate rotation-dependent lifetime.
    std::pair<ResourceId, Buffer *> cardinalWinner_{0, nullptr};
    std::size_t cardinalWinnerBytes_ = 0;
    // The 4-byte placeholder created at init to keep binding 28 never-unbound;
    // restored after the election window so the next canvas's default
    // dispatches retain the required binding state.
    Buffer *winnerPlaceholderBuf_ = nullptr;
    // The overflow sort's indirect step grids (mode 3 writes them; see
    // sortFaceRecords).
    Buffer *overflowSortArgsBuf_ = nullptr;
    // Reused key scratch for recomputeStoreTiesPossible's duplicate-cell scan
    // (capacity persists across frames — no per-tick allocation after the
    // first high-water mark).
    std::vector<std::uint64_t> tieScanCellScratch_;
    // Reused span list for the batched position flushes (same high-water-mark
    // capacity rule).
    std::vector<BufferUploadRange> positionUploadScratch_;
    // The canvas whose pool records and active mask voxelColorBuf_ and
    // voxelActiveMaskBuf_ hold, so its queued ranges alone are uploaded.
    // kNullEntity after the inverse re-voxelize dispatch authored both on
    // the GPU: the next CPU-owned canvas uploads its whole prefix.
    IREntity::EntityId recordBufferCanvas_ = IREntity::kNullEntity;
    // Assert builds: what the two buffers hold, for the upload audit, which
    // compares every kUploadAuditPeriod-th frame. Empty in IR_RELEASE.
    std::vector<C_Voxel> uploadedRecords_;
    std::vector<std::uint32_t> uploadedMask_;
    static constexpr std::uint32_t kUploadAuditPeriod = 8;
    std::uint32_t uploadAuditFrame_ = 0;
    // Bytes this frame's canvases uploaded to the two buffers; recorded into
    // the run witness by endTick.
    std::size_t frameRecordUploadBytes_ = 0;
    std::size_t frameMaskUploadBytes_ = 0;
    // Detached re-voxelize GPU scatter: fills binding 5 for a
    // DETACHED_REVOXELIZE pool from its resident locals + the canvas quat, in
    // place of the CPU flushStaticPositionRanges.
    ShaderProgram *revoxelizeProgram_ = nullptr;
    Buffer *revoxelizeParamsBuf_ = nullptr;
    // CPU staging for the params UBO; only the header and the groups a
    // dispatch uses are uploaded.
    RevoxelizeDetachedParams revoxelizeParams_{};
    Buffer *frameDataBuf_ = nullptr;
    Buffer *voxelPosBuf_ = nullptr;
    Buffer *voxelColorBuf_ = nullptr;
    Buffer *voxelActiveMaskBuf_ = nullptr;
    Buffer *voxelEntityIdBuf_ = nullptr;
    // The canvas whose pool ids voxelEntityIdBuf_ last received.
    IREntity::EntityId voxelEntityIdBufCanvas_ = IREntity::kNullEntity;
    Buffer *chunkVisBuf_ = nullptr;
    // Sun-swept caster mask retained while the optional occlusion pre-pass
    // mutates ChunkVisibilityBuffer in place for raster compaction.
    Buffer *sunFaceChunkVisBuf_ = nullptr;
    Buffer *indirectBuf_ = nullptr;
    // Copy of indirectBuf_ that no program binds: NVIDIA GL drains the queue
    // on the CPU before an indirect dispatch whose argument buffer a shader
    // can write, so the cardinal dispatches read their grids from here.
    Buffer *indirectArgsBuf_ = nullptr;
    // The per-axis twin: three axis regions of PerAxisIndirectDispatchParams.
    Buffer *perAxisIndirectArgsBuf_ = nullptr;
    // Copy of overflowSortArgsBuf_ the merge-ladder dispatches read.
    Buffer *overflowSortArgsCopyBuf_ = nullptr;
    Buffer *compactedBuf_ = nullptr;
    // Cull-statistics ring. Each compact's indirect params are copied into a
    // slot and read back once the submission that encoded the copy has
    // completed, so the diagnostic readback never waits for the GPU and never
    // reads a copy still queued. It grows to the compacts in flight: one per
    // voxel-pool canvas per frame, times the frames the backend queues.
    static constexpr int kMaxCullStatsSlots = 256;
    struct CullStatsProducer {
        bool perAxis_ = false;
        std::uint32_t poolSlots_ = 0;
        std::uint32_t sunFaceAdmitted_ = 0;
        bool winners_ = false;
    };
    IRRender::detail::GpuReadbackRing<CullStatsProducer, kMaxCullStatsSlots> cullStatsRing_{};
    std::vector<Buffer *> cullStatsBuffers_;
    bool countVoxelWinners_ = false;
    ShaderProgram *winnerCountProgram_ = nullptr;
    Buffer *winnerSeenBuf_ = nullptr;
    // Current-frame chunk-occlusion pass. The query
    // buffer is bound transiently on kBufferIndex_CompactedVoxelIndices (25) for
    // the pre-pass and the compacted-index buffer restored afterward — the Metal
    // 0-30 buffer table has no free index. `chunkOcclusionScratch_` holds the
    // per-frame CPU query upload (header at [0], one record per chunk after).
    ShaderProgram *occlusionProgram_ = nullptr;
    Buffer *chunkOcclusionQueryBuf_ = nullptr;
    std::vector<ChunkOcclusionQuery> chunkOcclusionScratch_;
    int maxPoolChunks_ = 0;
    // Per-axis store list-walk split. While the main canvas's per-axis
    // trixel canvases are active (smooth camera Z-yaw), the compact pass splits
    // its visible-voxel list into three axis-keyed regions — each voxel landing
    // in the regions whose axis it has an exposed face on — so each per-axis
    // dispatch walks only its ~1/3 region instead of re-reading the full list
    // 6× (3 axes × stage1/stage2) and rejecting 2/3 of its threads. No new
    // persistent bind point (the Metal buffer-index budget is full at 30):
    // these are bound onto 25/26 transiently for the per-axis dispatch via
    // bindRange, then 25/26 are restored to the full compact buffers.
    // perAxisRegionStride_ is the per-region element capacity (maxSingleVoxels
    // rounded up so each region's byte offset meets the SSBO offset alignment).
    Buffer *perAxisCompactedBuf_ = nullptr;
    Buffer *perAxisIndirectBuf_ = nullptr;
    int perAxisRegionStride_ = 0;
    // Each per-axis list region and indirect-params struct starts at a multiple
    // of this byte boundary so the per-axis dispatch can bindRange them onto
    // 25/26 (GL requires SSBO bindRange offsets to be multiples of
    // GL_SHADER_STORAGE_BUFFER_OFFSET_ALIGNMENT, <= 256 on real hardware). The
    // compact shader mirrors the indirect stride as kPerAxisIndirectStrideUints.
    static constexpr int kPerAxisSsboAlignBytes = 256;
    // Per-axis empty-cell compaction. Runs right after the
    // per-axis stores each frame; scans each axis distance canvas into the
    // component-owned compacted-cell buffers so the downstream per-axis compute
    // stages (AO / sun-shadow / lighting / resolve) and the framebuffer scatter
    // process only occupied cells. The buffers live on C_PerAxisTrixelCanvases
    // (same rotation-only lifecycle); this system only owns the shader program.
    ShaderProgram *cellCompactProgram_ = nullptr;
    // cheap 3-thread pass that derives the per-axis compute-indirect
    // dispatch dims from each axis's occupied count (kept off the compaction's
    // full-grid scan so that scan stays barrier-free).
    ShaderProgram *cellFinalizeProgram_ = nullptr;
    // Resets the per-axis stores at the previous rotating frame's listed cells.
    ShaderProgram *cellClearProgram_ = nullptr;
    static constexpr int kPerAxisCellCompactGroupSize = 16;
    FrameDataVoxelToCanvas frameData_{};
    // Resolved once per frame in beginTick; read by the per-entity tick.
    IRPrefab::SunShadow::ShadowFeederParams shadowFeederParams_{};
    IRPrefab::SunShadow::ShadowFeederParams sunFaceFeederParams_{};
    // gate instrument — a TEST-ONLY iso-texel pad on
    // frameData_.visibleIsoBounds_ and nothing else. Widening it (positive)
    // promotes off-screen shadow feeders in the [visible+kGpuMargin,
    // visible+kGpuMargin+pad) band to visibles; shrinking it (negative)
    // demotes on-screen winners to feeders. Default 0 ⇒ every uploaded byte
    // matches a build without the knob. Written through
    // IRPrefab::SunShadow::setFeederClassifyPadIso; the gate that drives it is
    // scripts/feeder-margin-verify.py.
    int feederClassifyPadIso_ = 0;
    // Non-vacuity witness for that gate's adequacy arm: OR of
    // shadowFeederRingNonEmpty over every non-detached canvas this frame, at
    // the UNPADDED boxes. False means there were no off-screen survivors for a
    // widened classify box to promote, so a "0 changed pixels" adequacy result
    // is tautological rather than evidence. Reset in beginTick; read through
    // IRPrefab::SunShadow::feederClassifyRingNonEmpty.
    bool frameShadowFeederRingNonEmpty_ = false;
    // Log-throttle state — emit the render-mode log line only when
    // mode or effective subdivisions change.
    int previousRenderMode_ = -1;
    int previousEffectiveSubdivisions_ = -1;
    // One-shot per-axis subdivision-cap warn throttle. Latches the last
    // (effSub, capped) pair logged so the "cap engaged, sub-voxel detail lost
    // while rotating" warning fires once per distinct cap transition rather than
    // every frame — mirrors the light-volume out-of-range one-shot warn.
    int previousCapWarnEffSub_ = -1;
    int previousCapWarnDensity_ = -1;
    // One-shot overflow-lane cap warn latch: the last dropped-entry
    // count already warned about, so the "overflow cap hit" line fires once
    // per distinct count rather than every rotating frame.
    std::uint32_t lastOverflowDropWarned_ = 0;
    std::uint32_t lastStoreDropWarned_ = 0;
    // measurement: IR_OVERFLOW_COUNT_LOG surfaces the per-frame overflow
    // entry count (ctrl instanceCount) each time it changes — the per-pose counts
    // the far-quadrant sweep records. Off by default (no per-frame log spam); read
    // once at system construction. lastOverflowCountLogged_ de-dups identical poses.
    bool overflowCountLogEnabled_ = std::getenv("IR_OVERFLOW_COUNT_LOG") != nullptr;
    std::uint32_t lastOverflowCountLogged_ = 0xFFFFFFFFu;
    // The canonical sort's dispatch count for the rotating
    // frame, logged under the same env gate each time it changes. An unflagged
    // pool — and, per the (ii) predicate, a flagged pool whose overflow list
    // was empty last completed frame — must read 0. The "structurally zero
    // added dispatches" claim is verified by this count, not by timing (which
    // cannot separate zero dispatches from cheap ones).
    std::uint32_t lastOverflowSortDispatchesLogged_ = 0xFFFFFFFFu;
    // Last canvas whose position SSBO contents were written to
    // `voxelPosBuf_`. Positions are otherwise pushed at mutation time by
    // `UPDATE_VOXEL_SET_CHILDREN`; we still need a per-canvas full
    // re-seed whenever the buffer's last-writer was a different canvas
    // (multi-canvas-with-voxels scenes share one bind point, so the
    // mutator pushes from a foreign canvas would have overwritten the
    // slots this dispatch is about to read). For the steady single-
    // canvas case the tracker is set on the first tick and never
    // re-fires.
    // NOTE: with N detached canvases every canvas triggers a mismatch on
    // the other N-1 ticks, producing N full position SSBO re-seeds per
    // frame. The pending-range coalescing optimization (used for the
    // single-canvas path) is bypassed for all but the last-ticked canvas.
    // Profile this path if the scene voxel count grows significantly.
    IREntity::EntityId lastUploadedCanvas_ = IREntity::kNullEntity;

    // Re-resolved every frame in beginTick — never held across frames. (.claude/rules/cpp-ecs.md)
    IREntity::EntityId perAxisCanvasEntity_ = IREntity::kNullEntity;
    C_PerAxisTrixelCanvases *perAxisCanvases_ = nullptr;
    // The cull viewport singleton, resolved in beginTick for the per-canvas
    // updater and every cull read in the tick.
    C_CullViewport *cullViewport_ = nullptr;

    // Fog-of-war column cull: a shared 1×1 all-visible texture bound at
    // image slot 0 of the compact dispatch for every canvas that has no
    // C_CanvasFogOfWar (detached, GUI, non-fog creations). The compact shader
    // short-circuits on imageSize().x <= 1, so the placeholder is a true no-op —
    // it exists only to satisfy Metal's "every bound texture slot must be
    // populated" requirement. The real fog window texture is bound for the
    // world fog canvas instead.
    Texture2D *fogCullPlaceholder_ = nullptr;
    // Analytic vision-circle UBO for the compact's fog cull (slot 27). Uploaded
    // + bound just before the compact so a column a live vision circle covers
    // survives the grid-only cull — the voxel-floor smooth-fog case. Its own
    // buffer (not FOG_TO_TRIXEL's) so STAGE_1 carries no creation-order
    // dependency and reads the CURRENT frame's circles, not a frame-stale copy.
    Buffer *fogObserverBuf_ = nullptr;
    // Fog window gather scratch: the drained pending field chunks, the plan,
    // and the RG32UI upload strip. System ticks are serial, so one high-water
    // set keeps the gather allocation-free across every fog canvas.
    IRPrefab::Fog::detail::WindowGatherScratch fogGather_;
    // The MAIN canvas's fog component, resolved + uploaded once per frame in
    // beginTick. A detached re-voxelize canvas carries no C_CanvasFogOfWar
    // of its own, but a WORLD-PLACED one cross-sections against the world vision
    // boundary, so its STAGE_1/STAGE_2 dispatch binds THIS world fog grid +
    // observers (recovering each voxel's world column from detachedWorldReceive).
    // Re-resolved every frame; never held across frames. Null unless the main
    // canvas has fog.
    C_CanvasFogOfWar *worldFog_ = nullptr;

    // Every DETACHED_REVOXELIZE canvas's resident locals buffer, resolved once
    // per frame in beginTick by IRPrefab::DetachedRevoxelize::syncResidentBuffers
    // and consumed by the per-entity tick. Keyed by canvas entity +
    // linear-scanned in the tick because the iterated canvas isn't in the system's
    // template params, and a re-voxelize canvas's C_DetachedRevoxelizeBuffer can't
    // be added to the archetype filter without dropping every other voxel-pool
    // canvas. The pointers are column addresses valid only within this frame's
    // ticks.
    std::vector<std::pair<IREntity::EntityId, C_DetachedRevoxelizeBuffer *>>
        detachedRevoxelizeBuffers_;

    std::vector<ivec3> detachedFaceCells_;
    std::unordered_set<std::int64_t> detachedFaceOccupancy_;

    // Zero / all-ones scratch for the inverse-resample re-voxelize path,
    // grown to a high-water mark and reused (cpp-ecs.md "no allocation in hot
    // ticks"). activeMaskClearScratch_ pre-clears the active-mask window the GPU
    // fill atomic-ORs onto; allVisibleChunkScratch_ marks every dest-slot chunk
    // visible (the model-space re-voxelize canvas shows the whole solid).
    std::vector<std::uint32_t> activeMaskClearScratch_;
    std::vector<std::uint32_t> allVisibleChunkScratch_;

    std::uint32_t uploadSunFaceChunkMask(
        const std::uint32_t *mask,
        std::size_t chunkWords,
        std::uint32_t admittedChunkCount,
        int effectiveVoxelCount
    ) {
        if (voxelFaceBaker_ == nullptr) {
            return 0;
        }
        sunFaceChunkVisBuf_->subData(0, chunkWords * sizeof(std::uint32_t), mask);
        std::uint32_t admittedVoxelCount = admittedChunkCount * IRRender::kVoxelChunkSize;
        const int tailSlots = effectiveVoxelCount % IRRender::kVoxelChunkSize;
        if (tailSlots != 0 && mask[chunkWords - 1] != 0u) {
            admittedVoxelCount -= IRRender::kVoxelChunkSize - static_cast<std::uint32_t>(tailSlots);
        }
        return admittedVoxelCount;
    }
    C_DetachedRevoxelizeBuffer *lookupDetachedRevoxelizeBuffer(IREntity::EntityId entity) const {
        for (const auto &[id, buffer] : detachedRevoxelizeBuffers_) {
            if (id == entity) {
                return buffer;
            }
        }
        return nullptr;
    }

    // Flush the pool's queued record and active-mask ranges (the whole live
    // prefix when another canvas, or the GPU, wrote the shared buffers since
    // this pool's last upload). The mask window is the whole words covering
    // the live prefix.
    void uploadPoolRecords(C_VoxelPool &pool, IREntity::EntityId canvas, std::size_t liveCount) {
        const bool holdsPool = recordBufferCanvas_ == canvas;
        bool audit = false;
        std::vector<C_Voxel> *uploadedRecords = nullptr;
        std::vector<std::uint32_t> *uploadedMask = nullptr;
#ifndef IR_RELEASE
        audit = uploadAuditFrame_ % kUploadAuditPeriod == 0;
        uploadedRecords = &uploadedRecords_;
        uploadedMask = &uploadedMask_;
#endif
        frameRecordUploadBytes_ += flushPendingPoolUploads(
            pool.getPendingRecordRanges(),
            pool.getColors(),
            liveCount,
            PoolUploadTarget{voxelColorBuf_, holdsPool},
            positionUploadScratch_,
            uploadedRecords,
            audit,
            "VoxelColorBuffer"
        );
        frameMaskUploadBytes_ += flushPendingPoolUploads(
            pool.getPendingMaskWordRanges(),
            pool.getActiveMask(),
            (liveCount + kVoxelActiveMaskBits - 1) / kVoxelActiveMaskBits,
            PoolUploadTarget{voxelActiveMaskBuf_, holdsPool},
            positionUploadScratch_,
            uploadedMask,
            audit,
            "VoxelActiveMaskBuffer"
        );
        recordBufferCanvas_ = canvas;
    }

    // Fill the GPU buffers for a DETACHED_REVOXELIZE pool, replacing the CPU
    // flushStaticPositionRanges. Two modes (see RevoxelizeDetachedParams):
    // IDENTITY / source path — one thread per live voxel rotates+rounds
    //     its resident local into binding 5; the CPU still uploads color + active.
    // INVERSE resample (rotating, or any pool hosting cell groups) — one thread
    //     per DEST cell of each group's rotated-AABB cube inverse-looks-up that
    //     group's source grid and authors position + color + active for occupied
    //     dest slots (hole-free). The active-mask window is pre-cleared here so
    //     the fill's atomic-OR starts from zero; the CPU color/active uploads
    //     are skipped by the caller.
    // The SHADER_STORAGE barrier makes the writes visible to the compact +
    // stage-1 reads later in this tick. Returns the dispatch domain size (D dest
    // cells when inverse, else the live source count) so the caller drives the
    // shared compact + frame `voxelCount` from the right slot range.
    int dispatchReVoxelize(
        C_DetachedRevoxelizeBuffer &buffer,
        const C_VoxelPool &voxelPool,
        const C_CanvasLocalRotation &canvasRotation,
        int liveVoxelCount,
        bool isInverse
    ) {
        constexpr int kLocalSize = 64;

        if (!isInverse) {
            revoxelizeParams_.canvasRotation_ = canvasRotation.rotation_;
            revoxelizeParams_.dest_ = ivec4(liveVoxelCount, 0, 0, 0);
            revoxelizeParamsBuf_
                ->subData(0, offsetof(RevoxelizeDetachedParams, groups_), &revoxelizeParams_);

            revoxelizeProgram_->use();
            voxelPosBuf_->bindBase(BufferTarget::SHADER_STORAGE, kBufferIndex_SingleVoxelPositions);
            buffer.residentLocals_.second->bindBase(
                BufferTarget::SHADER_STORAGE,
                kBufferIndex_LocalVoxelPositions
            );
            revoxelizeParamsBuf_->bindBase(
                BufferTarget::UNIFORM,
                kBufferIndex_RevoxelizeDetachedParams
            );

            const ivec2 grid =
                voxelDispatchGridForCount(IRMath::divCeil(liveVoxelCount, kLocalSize));
            IRRender::device()->dispatchCompute(grid.x, grid.y, 1);
            IRRender::device()->memoryBarrier(BarrierType::SHADER_STORAGE);
            return liveVoxelCount;
        }

        // The implicit single group rides the canvas pose; posted groups carry
        // their own. The seeds were built from this same span list in beginTick.
        const std::vector<VoxelCellGroup> &posted = voxelPool.getCellGroups();
        const bool explicitGroups = voxelPool.hostsCellGroups();
        IR_ASSERT(
            buffer.groups_.size() == (explicitGroups ? posted.size() : std::size_t{1}),
            "re-voxelize group seeds ({}) do not match the pool's cell groups ({})",
            buffer.groups_.size(),
            explicitGroups ? posted.size() : std::size_t{1}
        );

        // Pre-clear the active-mask window the fill atomic-ORs onto (empty dest
        // cells must read back inactive). The upload precedes the dispatch in the
        // command stream, so the clear lands before the fill's atomic writes.
        const int destCount = buffer.destCount_;
        const int activeWords = IRMath::divCeil(destCount, static_cast<int>(kVoxelActiveMaskBits));
        if (static_cast<int>(activeMaskClearScratch_.size()) < activeWords) {
            activeMaskClearScratch_.resize(activeWords, 0u);
        }
        voxelActiveMaskBuf_->subData(
            0,
            static_cast<std::size_t>(activeWords) * sizeof(std::uint32_t),
            activeMaskClearScratch_.data()
        );

        const int groupCount = static_cast<int>(buffer.groups_.size());
        for (int first = 0; first < groupCount; first += kRevoxelizeGroupsPerDispatch) {
            const int batch = IRMath::min(kRevoxelizeGroupsPerDispatch, groupCount - first);
            for (int k = 0; k < batch; ++k) {
                const RevoxelizeGroupSeed &seed = buffer.groups_[first + k];
                const vec4 rotation =
                    explicitGroups ? posted[first + k].rotation_ : canvasRotation.rotation_;
                const vec3 translation = explicitGroups ? posted[first + k].translation_ : vec3(0);
                revoxelizeParams_.groups_[k] = IRPrefab::DetachedRevoxelize::groupParams(
                    seed,
                    rotation,
                    translation,
                    buffer.anchor_
                );
            }
            const RevoxelizeGroupSeed &firstSeed = buffer.groups_[first];
            const RevoxelizeGroupSeed &lastSeed = buffer.groups_[first + batch - 1];
            const int batchSlots = lastSeed.destSlotBase_ +
                                   lastSeed.destSide_ * lastSeed.destSide_ * lastSeed.destSide_ -
                                   firstSeed.destSlotBase_;
            revoxelizeParams_.canvasRotation_ = canvasRotation.rotation_;
            revoxelizeParams_.dest_ = ivec4(batchSlots, batch, firstSeed.destSlotBase_, 1);
            revoxelizeParams_.phase_ = vec4(buffer.anchor_, 0.0f);
            revoxelizeParamsBuf_->subData(
                0,
                offsetof(RevoxelizeDetachedParams, groups_) +
                    static_cast<std::size_t>(batch) * sizeof(RevoxelizeGroupParams),
                &revoxelizeParams_
            );

            revoxelizeProgram_->use();
            voxelPosBuf_->bindBase(BufferTarget::SHADER_STORAGE, kBufferIndex_SingleVoxelPositions);
            voxelColorBuf_->bindBase(BufferTarget::SHADER_STORAGE, kBufferIndex_SingleVoxelColors);
            voxelActiveMaskBuf_->bindBase(
                BufferTarget::SHADER_STORAGE,
                kBufferIndex_VoxelActiveMask
            );
            buffer.sourceGrid_.second->bindBase(
                BufferTarget::SHADER_STORAGE,
                kBufferIndex_RevoxelizeSourceGrid
            );
            revoxelizeParamsBuf_->bindBase(
                BufferTarget::UNIFORM,
                kBufferIndex_RevoxelizeDetachedParams
            );

            const ivec2 grid = voxelDispatchGridForCount(IRMath::divCeil(batchSlots, kLocalSize));
            IRRender::device()->dispatchCompute(grid.x, grid.y, 1);
        }
        IRRender::device()->memoryBarrier(BarrierType::SHADER_STORAGE);
        return destCount;
    }

    // Route the visible voxel faces into the three per-axis trixel canvases for
    // smooth camera Z-yaw. Runs only on the main world canvas and
    // ONLY while rotating (the per-axis textures are allocated). Reuses this
    // frame's compacted-voxel list + indirect dispatch params (the single-
    // canvas pass already populated them), re-binding each axis canvas's
    // textures and flipping `perAxisRoute_` so the shaders route + continuously
    // reposition that axis's face. The single canvas the framebuffer still
    // reads is untouched; the framebuffer consumer composites these canvases.
    // Restores the UBO to the main-canvas
    // frame data on exit so downstream stages (AO, lighting, fog) are
    // unaffected.
    // overflow-lane ctrl-block bookkeeping. The block is {indexCount,
    // instanceCount, firstIndex, baseVertex, baseInstance, droppedCount,
    // unsampledCount, hiddenCount}; the append atomically advances
    // instanceCount and the three counters, and the component's constant seed
    // restores everything each rotating frame through a GPU-side copy, behind
    // the previous frame's atomics.
    void resetOverflowCtrl(const C_PerAxisTrixelCanvases &axes) {
        IRRender::resetBufferFromSeed(
            axes.overflowCtrlSeed_.second,
            axes.winnerIds_.second,
            axes.ctrlOffsetBytes(),
            kOverflowCtrlBytes
        );
    }
    static constexpr std::size_t kOverflowCtrlBytes =
        C_PerAxisTrixelCanvases::kOverflowCtrlUints * sizeof(std::uint32_t);

    // Cap overflow must never be silent: read every settled ctrl-block copy
    // whose submission has completed (a read of the live block would drain
    // the queue on GL), record each in the run witness, and one-shot-warn
    // when the newest dropped entries. The newest count remains a run witness;
    // current-frame CPU state bounds the encoded sort stages.
    void warnOverflowDropsIfAny(C_PerAxisTrixelCanvases &axes) {
        IR_PROFILE_SCOPE("vs1_pa_ctrl_readback");
        using CtrlBlock = std::array<std::uint32_t, C_PerAxisTrixelCanvases::kOverflowCtrlUints>;
        CtrlBlock ctrl{};
        std::uint64_t newestFrame = 0;
        axes.overflowCtrlRing_.drainCompleted(
            IRRender::device()->completedSubmissionSerial(),
            [&](int slot, const C_PerAxisTrixelCanvases::OverflowCtrlProducer &producer) {
                CtrlBlock sample{};
                axes.overflowCtrlBuffers_[static_cast<std::size_t>(slot)]
                    .second->getSubData(0, sizeof(sample), sample.data());
                renderRunWitness().recordOverflow(
                    sample[1],
                    sample[C_PerAxisTrixelCanvases::kOverflowCtrlDroppedWord],
                    sample[C_PerAxisTrixelCanvases::kOverflowCtrlStoreDroppedWord],
                    static_cast<std::uint32_t>(axes.overflowCap_)
                );
                renderRunWitness().recordOverflowRejection(
                    sample[1],
                    sample[C_PerAxisTrixelCanvases::kOverflowCtrlDroppedWord],
                    sample[C_PerAxisTrixelCanvases::kOverflowCtrlUnsampledWord],
                    sample[C_PerAxisTrixelCanvases::kOverflowCtrlHiddenWord]
                );
                if (producer.frame_ >= newestFrame) {
                    newestFrame = producer.frame_;
                    ctrl = sample;
                }
            }
        );
        if (newestFrame == 0) {
            return;
        }
        axes.settledOverflowCount_ = ctrl[1];
        axes.settledStoreDropCount_ = ctrl[C_PerAxisTrixelCanvases::kOverflowCtrlStoreDroppedWord];
        const std::uint32_t dropped = ctrl[C_PerAxisTrixelCanvases::kOverflowCtrlDroppedWord];
        if (dropped > 0 && dropped != lastOverflowDropWarned_) {
            IRE_LOG_WARN(
                "Per-axis overflow list dropped {} entries last "
                "rotating frame (cap {}); revealed-sliver coverage may be "
                "incomplete while rotating (#2333).",
                dropped,
                axes.overflowCap_
            );
            lastOverflowDropWarned_ = dropped;
        }
        const std::uint32_t storeDropped = axes.settledStoreDropCount_;
        if (storeDropped > 0 && storeDropped != lastStoreDropWarned_) {
            IRE_LOG_WARN(
                "Per-axis face store dropped {} out-of-range writes last rotating frame "
                "(headroom {} cells, cap {}); rotating coverage is incomplete.",
                storeDropped,
                axes.heightHeadroom_,
                IRPrefab::PerAxisCanvas::kMaxHeightHeadroom
            );
            lastStoreDropWarned_ = storeDropped;
        }
        // per-pose overflow entry count for the far-quadrant cost sweep.
        // ctrl[1] is the indirect-draw instanceCount = live overflow entries.
        if (overflowCountLogEnabled_) {
            const std::uint32_t count = ctrl[1];
            if (count != lastOverflowCountLogged_) {
                IRE_LOG_INFO(
                    "[overflow-count] per-axis overflow entries: {} "
                    "(cap {}).",
                    count,
                    axes.overflowCap_
                );
                lastOverflowCountLogged_ = count;
            }
        }
    }

    // Records sort by masked word 0, then words 2 and 1, the cut flag, and word 3.
    // The caller owns capacity and the settled count at layout.y + 1.
    // Mode 3 writes the step grids into overflowSortArgsBuf_, bound on
    // kBufferIndex_IndirectDispatchParams for that dispatch only; 26 then
    // returns to indirectBuf_, its binding outside the per-axis window. The
    // merge ladder dispatches from a copy no program binds: NVIDIA GL stalls
    // the CPU until the GPU drains when an indirect dispatch reads arguments
    // from a buffer a shader wrote.
    std::uint32_t sortFaceRecords(Buffer *scratch, ivec4 layout, std::uint32_t dispatchSpan) {
        const ivec4 previousLayout = frameData_.overflowScratchLayout_;
        frameData_.overflowScratchLayout_ = layout;
        frameDataBuf_->subData(
            offsetof(FrameDataVoxelToCanvas, overflowScratchLayout_),
            sizeof(layout),
            &layout
        );
        scratch->bindBase(BufferTarget::SHADER_STORAGE, kBufferIndex_PerAxisResolveScratch);
        std::uint32_t sortDispatches = 0;
        IRRender::device()->memoryBarrier(BarrierType::SHADER_STORAGE);
        overflowSortProgram_->use();
        auto sortStep = [&](int mode,
                            std::uint32_t k,
                            std::uint32_t pLo,
                            std::uint32_t pHi,
                            std::uint32_t commandIndex) {
            frameData_.overflowSortStep_ =
                ivec4(mode, static_cast<int>(k), static_cast<int>(pLo), static_cast<int>(pHi));
            // Partial upload of just the step descriptor — the rest of
            // the frame data is unchanged across the network steps.
            frameDataBuf_->subData(
                static_cast<std::ptrdiff_t>(offsetof(FrameDataVoxelToCanvas, overflowSortStep_)),
                sizeof(ivec4),
                &frameData_.overflowSortStep_
            );
            if (mode == 3) {
                overflowSortArgsBuf_->bindBase(
                    BufferTarget::SHADER_STORAGE,
                    kBufferIndex_IndirectDispatchParams
                );
                IRRender::device()->dispatchCompute(1, 1, 1);
                indirectBuf_->bindBase(
                    BufferTarget::SHADER_STORAGE,
                    kBufferIndex_IndirectDispatchParams
                );
                IRRender::publishIndirectArgs(
                    overflowSortArgsBuf_,
                    0,
                    overflowSortArgsCopyBuf_,
                    0,
                    detail::kOverflowSortArgsBytes
                );

            } else {
                IRRender::device()->dispatchComputeIndirect(
                    overflowSortArgsCopyBuf_,
                    static_cast<std::ptrdiff_t>(
                        commandIndex * C_PerAxisTrixelCanvases::kOverflowSortCommandUints *
                        sizeof(std::uint32_t)
                    )
                );
            }
            IRRender::device()->memoryBarrier(BarrierType::SHADER_STORAGE);
            ++sortDispatches;
        };
        detail::forEachOverflowSortStep(dispatchSpan, sortStep);
        frameData_.overflowScratchLayout_ = previousLayout;
        frameDataBuf_->subData(
            offsetof(FrameDataVoxelToCanvas, overflowScratchLayout_),
            sizeof(previousLayout),
            &previousLayout
        );
        return sortDispatches;
    }

    // @p sortOverflowEntries is the ticking pool's storeTiesPossible_
    // flag: displaced voxels sharing a rounded cell are what produce the
    // equal-key overflow entries whose draw order the canonical sort
    // exists to pin. An unflagged pool cannot produce that tie class from the
    // cardinal store, so it skips the sort entirely. The flag
    // determines eligibility; current-frame GPU counts determine the sort work.
    void dispatchPerAxisCanvases(
        C_PerAxisTrixelCanvases &axes,
        C_CanvasFogOfWar *fog,
        bool sortOverflowEntries,
        std::uint32_t admittedChunkCount,
        std::uint32_t liveVoxelCount
    ) {
        IR_PROFILE_SCOPE("vs1_per_axis");
        // Fog cut-face / own-column-clip input for the per-axis rotation route
        // the real fog window on the main world canvas, else the 1×1
        // all-visible placeholder so a rotating non-fog scene short-circuits the
        // shader test and stays byte-identical. The live vision circles were
        // uploaded into fogObserverBuf_ by the compact pass earlier in this same
        // per-canvas tick (the per-axis canvas is always the main canvas), so we
        // only bind it here — mirror of the single-canvas STAGE_1/2 binds.
        Texture2D *fogTex = (fog != nullptr) ? fog->getTexture() : fogCullPlaceholder_;
        // Per-axis canvas uses the fractional-offset encoding; valid
        // values exceed kTrixelDistanceMaxDistance, so INT_MAX is the sentinel.
        static constexpr std::int32_t kDistanceClear =
            static_cast<std::int32_t>(IRConstants::kPerAxisTrixelDistanceEmpty);
        const u8vec4 kColorClear{0, 0, 0, 0};
        const uvec2 kEntityIdClear{0u, 0u};

        // Preserve the main canvas's frame-data fields the per-axis pass
        // overwrites, so the buffer is restored byte-for-byte on exit.
        const ivec2 mainOffsetZ1 = frameData_.trixelCanvasOffsetZ1_;
        const ivec2 mainCanvasSize = frameData_.canvasSizePixels_;
        const int uncappedSub = frameData_.voxelRenderOptions_.y;

        // Cap the per-axis lattice density so face-local cells stay inside the
        // bounded per-axis canvas. The canvas isn't sized for the
        // ×subPerAxis lattice, so a large effSub (high voxel_render_subdivisions
        // or zoom) overflows it and on-screen faces are silently clipped to
        // background. The capped value rides in voxelRenderOptions_.y so the
        // store shader (subPerAxis + trixelFrameOffset), the per-axis AO/lighting
        // world recovery, and the framebuffer scatter all share one consistent
        // world↔cell scale. Restored to uncappedSub on exit (cardinal /
        // single-canvas / detached paths are unaffected).
        const int cappedSub = IRPrefab::PerAxisCanvas::subdivisionDensity();
        frameData_.voxelRenderOptions_.y = cappedSub;
        if (cappedSub < uncappedSub &&
            (uncappedSub != previousCapWarnEffSub_ || cappedSub != previousCapWarnDensity_)) {
            IRE_LOG_INFO(
                "Per-axis Z-yaw store: subdivision density capped {} -> {} so "
                "on-screen voxel faces aren't clipped by the bounded per-axis "
                "canvas (#1431); sub-voxel detail reduced while rotating only.",
                uncappedSub,
                cappedSub
            );
            previousCapWarnEffSub_ = uncappedSub;
            previousCapWarnDensity_ = cappedSub;
        }

        const ivec2 perAxisOffsetZ1 = IRMath::trixelOriginOffsetZ1(axes.size_);
        // The unified resolve scratch — [winnerIds][reserved]
        // [ctrl][overflow entries] — bound whole for every per-axis dispatch
        // (transient reuse of kBufferIndex_PerAxisResolveScratch — free during
        // the per-axis window; the resolve + BAKE consumers re-bind it
        // themselves). winnerScratchBytes covers exactly region 0 (the winner
        // ids), so the per-axis fillBuffer reset below is unchanged.
        const std::size_t winnerScratchBytes = static_cast<std::size_t>(axes.size_.x) *
                                               static_cast<std::size_t>(axes.size_.y) *
                                               sizeof(std::uint32_t);
        axes.winnerIds_.second->bindBase(
            BufferTarget::SHADER_STORAGE,
            kBufferIndex_PerAxisResolveScratch
        );

        // Overflow lane bookkeeping. Read last rotating
        // frame's drop counter for the one-shot cap warn (before the reset
        // clears it), reset the ctrl block (draw args + counters), and reset
        // the aligned winner region to the 0xFFFFFFFF empty
        // sentinel in one prefix fill ([0, ctrlBase) — the winner region is
        // re-filled per axis before its election below anyway).
        warnOverflowDropsIfAny(axes);
        resetOverflowCtrl(axes);
        IRRender::device()->fillBuffer(
            axes.winnerIds_.second,
            static_cast<std::size_t>(axes.ctrlBaseUints_) * sizeof(std::uint32_t),
            0xFFu
        );
        frameData_.overflowScratchLayout_ = axes.overflowScratchLayout();

        frameData_.trixelCanvasOffsetZ1_ = perAxisOffsetZ1;
        frameData_.canvasSizePixels_ = axes.size_;

        // Per-axis store list-walk split: each axis dispatches over
        // only its own ~1/3 region of the compacted list (every voxel in it
        // already has an exposed face on this axis), one invocation per entry
        // taking the entry's visible-triplet slot on this axis. Bind this
        // axis's region + indirect-params struct onto the 25/26 the per-axis
        // kernels read (from offset 0 of the bound range). The compact filled
        // these in the split pass above, including the one-invocation-per-entry
        // dispatch grid. Offsets are kPerAxisSsboAlignBytes-aligned by
        // construction.
        auto bindAxisListRegions = [&](int axis) -> std::ptrdiff_t {
            const std::ptrdiff_t regionOffsetBytes = static_cast<std::ptrdiff_t>(axis) *
                                                     perAxisRegionStride_ *
                                                     static_cast<int>(sizeof(std::uint32_t));
            const std::ptrdiff_t indirectOffsetBytes =
                static_cast<std::ptrdiff_t>(axis) * kPerAxisSsboAlignBytes;
            perAxisCompactedBuf_->bindRange(
                BufferTarget::SHADER_STORAGE,
                kBufferIndex_CompactedVoxelIndices,
                regionOffsetBytes,
                static_cast<size_t>(perAxisRegionStride_) * sizeof(std::uint32_t)
            );
            perAxisIndirectBuf_->bindRange(
                BufferTarget::SHADER_STORAGE,
                kBufferIndex_IndirectDispatchParams,
                indirectOffsetBytes,
                sizeof(VoxelIndirectDispatchParams)
            );
            return indirectOffsetBytes;
        };
        auto uploadAxisFrameData = [&](int axis) {
            frameData_.perAxisRoute_ = axis + 1;
            frameDataBuf_->subData(0, sizeof(FrameDataVoxelToCanvas), &frameData_);
        };

        // Dispatch order per rotating frame: cardinal stores ×3 →
        // barrier → per axis {election → stage 2} → occupied-cell
        // compaction → occluder prepass and pyramid → overflow append ×3 →
        // barrier → overflow canonical sort. The append reads each axis's
        // settled distance store and, through the pyramid, the depth of the
        // faces that won their cells, so it follows the pass that lists them.
        //
        // Store pass — clears + cardinal stores. Each list pass is its own
        // per-axis program, launched one invocation per list entry.
        // Each dispatch group owns a GPU row so the rotating burst is
        // attributable by operation (the braces bound the
        // timers, not the GPU bindings).
        {
            GpuSubStageScope storeScope("voxelPerAxisStore");
            IR_PROFILE_SCOPE("vs1_pa_store");
            const bool resetListedCells = axes.storeCellsListed_;
            if (resetListedCells) {
                resetListedStoreCells(axes);
            }
            perAxisStoreProgram_->use();
            for (int axis = 0; axis < C_PerAxisTrixelCanvases::kAxisCount; ++axis) {
                auto &tex = axes.axes_[axis];
                Texture2D *distances = tex.distances_.second;

                if (!resetListedCells) {
                    IRRender::device()->clearTexImage(distances, 0, &kDistanceClear);
                    tex.colors_.second->clear(
                        PixelDataFormat::RGBA,
                        PixelDataType::UNSIGNED_BYTE,
                        &kColorClear[0]
                    );
                    tex.entityIds_.second->clear(
                        PixelDataFormat::RG_INTEGER,
                        PixelDataType::UINT32,
                        &kEntityIdClear
                    );
                }

                uploadAxisFrameData(axis);
                const std::ptrdiff_t indirectOffsetBytes = bindAxisListRegions(axis);

                // STAGE_1 reads the fog grid (slot 0) + observers (binding 27) for its
                // per-voxel fog clip + cut-face test. The per-axis
                // rotation route now runs that clip/cut too, so bind the REAL
                // fog grid (or the placeholder on a non-fog canvas — short-circuits,
                // byte-identical) + the live observer buffer here, not a no-op
                // placeholder. Without the live grid a rotating boundary object would
                // render its hidden half as black hard-fog instead of clipping + cut.
                fogTex->bindAsImage(0, TextureAccess::READ_ONLY, TextureFormat::RG32UI);
                fogObserverBuf_->bindBase(BufferTarget::UNIFORM, kBufferIndex_FogObservers);
                distances->bindAsImage(1, TextureAccess::READ_ONLY, TextureFormat::R32I);
                IRRender::device()->dispatchComputeIndirect(
                    perAxisIndirectArgsBuf_,
                    indirectOffsetBytes
                );
            }
            // All three distance stores settled — read below by the elections,
            // stage 2's depth re-test and the append's cardinal-winner test.
            IRRender::device()->memoryBarrier(BarrierType::SHADER_IMAGE_ACCESS);
            // Order the control reset and prefix fill on binding 28 before the
            // elections and the append's atomics on the current-frame counters.
            IRRender::device()->memoryBarrier(BarrierType::SHADER_STORAGE);
        }

        {
            GpuSubStageScope finalizeScope("voxelPerAxisFinalize");
            IR_PROFILE_SCOPE("vs1_pa_finalize");
            // Winner election + stage 2, per axis. The
            // winner scratch (region 0) is serially reused across axes: refill to
            // the no-winner sentinel, elect this axis's winners, then let stage 2's
            // guard admit exactly one tied face per cell.
            for (int axis = 0; axis < C_PerAxisTrixelCanvases::kAxisCount; ++axis) {
                auto &tex = axes.axes_[axis];
                Texture2D *colors = tex.colors_.second;
                Texture2D *distances = tex.distances_.second;
                Texture2D *entityIds = tex.entityIds_.second;

                // reset the winner scratch to the no-winner sentinel
                // (0xFFFFFFFF — a repeating byte, so both backends fill GPU-side)
                // before this axis's winner-resolve dispatch below.
                IRRender::device()->fillBuffer(axes.winnerIds_.second, winnerScratchBytes, 0xFFu);

                perAxisWinnerResolveProgram_->use();
                uploadAxisFrameData(axis);
                const std::ptrdiff_t indirectOffsetBytes = bindAxisListRegions(axis);
                fogTex->bindAsImage(0, TextureAccess::READ_ONLY, TextureFormat::RG32UI);
                fogObserverBuf_->bindBase(BufferTarget::UNIFORM, kBufferIndex_FogObservers);
                distances->bindAsImage(1, TextureAccess::READ_ONLY, TextureFormat::R32I);
                IRRender::device()->dispatchComputeIndirect(
                    perAxisIndirectArgsBuf_,
                    indirectOffsetBytes
                );
                // The winner SSBO writes must land before stage 2's guard reads.
                IRRender::device()->memoryBarrier(BarrierType::SHADER_STORAGE);

                perAxisColorProgram_->use();
                colors->bindAsImage(0, TextureAccess::WRITE_ONLY, TextureFormat::RGBA8);
                distances->bindAsImage(1, TextureAccess::WRITE_ONLY, TextureFormat::R32I);
                entityIds->bindAsImage(2, TextureAccess::WRITE_ONLY, TextureFormat::RG32UI);
                // STAGE_2 re-evaluates STAGE_1's cut-face predicate so its
                // colour tap lands on the same faces. Slot 0 is the colour output here,
                // so the fog grid binds on slot 3 (slots 1/2 = distance + entity-id).
                // Same real-grid-or-placeholder choice as STAGE_1 above.
                fogTex->bindAsImage(3, TextureAccess::READ_ONLY, TextureFormat::RG32UI);
                fogObserverBuf_->bindBase(BufferTarget::UNIFORM, kBufferIndex_FogObservers);
                IRRender::device()->dispatchComputeIndirect(
                    perAxisIndirectArgsBuf_,
                    indirectOffsetBytes
                );
                IRRender::device()->memoryBarrier(BarrierType::SHADER_IMAGE_ACCESS);
            }
        }

        // Compact each axis's occupied cells: the occluder prepass, the
        // downstream per-axis compute stages (AO / sun-shadow / lighting /
        // resolve) and the framebuffer scatter dispatch and draw over only
        // those. Stage 2's distance-canvas writes are already barrier'd.
        compactPerAxisCells(axes);

        {
            GpuSubStageScope overflowScope("voxelPerAxisOverflow");
            IR_PROFILE_SCOPE("vs1_pa_overflow");
            // The cell-path faces are in the final image, so their depth is a
            // valid occluder for every overflow face this frame.
            if (overflowRejectionReady_) {
                buildOverflowOccluders(axes);
            }
            frameData_.overflowScratchLayout_.x = overflowRejectionReady_ ? 1 : 0;
            // Overflow append: exposed faces that lost their cardinal store
            // cell append scatter entries for finite-quad rasterization, unless
            // the occluder pyramid proves their footprint hidden.
            overflowAppendProgram_->use();
            // The append kernel declares the scatter frame data on slot 3 and
            // the pyramid on texture slot 2 whether or not it tests. The
            // composite owns slot 3 and binds it once, so only a pipeline
            // without that system needs a stand-in there.
            if (scatterFrameBuf_ == nullptr) {
                frameDataBuf_->bindBase(
                    BufferTarget::UNIFORM,
                    kBufferIndex_FrameDataUniformIsoTriangles
                );
            }
            for (int axis = 0; axis < C_PerAxisTrixelCanvases::kAxisCount; ++axis) {
                uploadAxisFrameData(axis);
                const std::ptrdiff_t indirectOffsetBytes = bindAxisListRegions(axis);
                fogTex->bindAsImage(0, TextureAccess::READ_ONLY, TextureFormat::RG32UI);
                fogObserverBuf_->bindBase(BufferTarget::UNIFORM, kBufferIndex_FogObservers);
                axes.axes_[axis].distances_.second->bindAsImage(
                    1,
                    TextureAccess::READ_ONLY,
                    TextureFormat::R32I
                );
                axes.occluderPyramid_.second->bind(2);
                IRRender::device()->dispatchComputeIndirect(
                    perAxisIndirectArgsBuf_,
                    indirectOffsetBytes
                );
            }
            frameData_.overflowScratchLayout_.x = 0;
            // GPU-authored commands size work from the current list. The CPU opens
            // enough merge stages for every face the admitted voxel slots can emit.
            std::uint32_t sortDispatches = 0;
            std::uint32_t dispatchSpan = 0;
            if (sortOverflowEntries) {
                const std::uint32_t cap = static_cast<std::uint32_t>(axes.overflowCap_);
                const std::uint32_t entryBound =
                    detail::overflowSortEntryBound(admittedChunkCount, liveVoxelCount, cap);
                dispatchSpan = detail::overflowSortDispatchSpan(entryBound, cap);
                sortDispatches = sortFaceRecords(
                    axes.winnerIds_.second,
                    axes.overflowScratchLayout(),
                    dispatchSpan
                );
            }
            if (overflowCountLogEnabled_ && sortDispatches != lastOverflowSortDispatchesLogged_) {
                IRE_LOG_INFO(
                    "[overflow-sort] canonical-sort dispatches this rotating frame: "
                    "{} (storeTiesPossible={}, admittedChunks={}, liveVoxels={}, "
                    "laggedOverflowCount={}, dispatchSpan={}, cap {}).",
                    sortDispatches,
                    sortOverflowEntries,
                    admittedChunkCount,
                    liveVoxelCount,
                    axes.settledOverflowCount_,
                    dispatchSpan,
                    axes.overflowCap_
                );
                lastOverflowSortDispatchesLogged_ = sortDispatches;
            }
            // The settled ctrl block feeds the overflow indirect draw in
            // TRIXEL_TO_FRAMEBUFFER through its args copy, and the CPU readback
            // two frames from now through the ring.
            IRRender::device()->memoryBarrier(BarrierType::SHADER_STORAGE);
            IRRender::publishIndirectArgs(
                axes.winnerIds_.second,
                axes.ctrlOffsetBytes(),
                axes.overflowDrawArgs_.second,
                0,
                kOverflowCtrlBytes
            );
            const int ctrlSlot = axes.overflowCtrlRing_.write(
                IRRender::device()->submissionSerial(),
                {++axes.overflowCtrlFrames_}
            );
            if (ctrlSlot == static_cast<int>(axes.overflowCtrlBuffers_.size())) {
                axes.overflowCtrlBuffers_.push_back(
                    IRRender::createResource<Buffer>(
                        nullptr,
                        kOverflowCtrlBytes,
                        BUFFER_STORAGE_DYNAMIC
                    )
                );
            }
            IRRender::device()->copyBufferSubData(
                axes.winnerIds_.second,
                axes.ctrlOffsetBytes(),
                axes.overflowCtrlBuffers_[static_cast<std::size_t>(ctrlSlot)].second,
                0,
                kOverflowCtrlBytes
            );
            // The compaction's finalize ran before the append; the overflow
            // relight and fog dispatch from the settled count.
            finalizePerAxisDispatchArgs(axes);
        }

        // Restore the full compact buffers to 25/26 so the next canvas's compact +
        // single-canvas path read/write them (the split pass + the bindRange loop
        // above left the per-axis buffers bound there).
        compactedBuf_->bindBase(BufferTarget::SHADER_STORAGE, kBufferIndex_CompactedVoxelIndices);
        indirectBuf_->bindBase(BufferTarget::SHADER_STORAGE, kBufferIndex_IndirectDispatchParams);

        // Restore the main-canvas frame data so downstream stages read the
        // exact UBO state the single-canvas pass left.
        frameData_.perAxisRoute_ = 0;
        frameData_.trixelCanvasOffsetZ1_ = mainOffsetZ1;
        frameData_.canvasSizePixels_ = mainCanvasSize;
        frameData_.voxelRenderOptions_.y = uncappedSub;
        frameDataBuf_->subData(0, sizeof(FrameDataVoxelToCanvas), &frameData_);
    }

    // Write the empty state at every cell the previous rotating frame's
    // compaction listed, on all three stores. Every store write since the last
    // clear sits at a listed cell (compactPerAxisCells), so this equals a whole
    // clear. Runs before this frame's compaction resets the list; borrows slots
    // 25/26, which the store loop rebinds per axis.
    void resetListedStoreCells(C_PerAxisTrixelCanvases &axes) {
        cellClearProgram_->use();
        IRPrefab::PerAxisCanvas::dispatchPerAxisCells(axes, [&](int axis) {
            auto &tex = axes.axes_[axis];
            tex.colors_.second->bindAsImage(0, TextureAccess::WRITE_ONLY, TextureFormat::RGBA8);
            tex.distances_.second->bindAsImage(1, TextureAccess::WRITE_ONLY, TextureFormat::R32I);
            tex.entityIds_.second->bindAsImage(2, TextureAccess::WRITE_ONLY, TextureFormat::RG32UI);
        });
        // The store taps atomic-min into the reset distances: an image on GL,
        // the scratch buffer on Metal.
        IRRender::device()->memoryBarrier(BarrierType::SHADER_IMAGE_ACCESS);
        IRRender::device()->memoryBarrier(BarrierType::SHADER_STORAGE);
    }

    // Per-axis empty-cell compaction. Scan each per-axis distance
    // canvas and append its occupied cells into the component-owned compacted-cell
    // region, filling the indirect args the framebuffer scatter DRAWS from AND the
    // compute-indirect dispatch dims the per-axis AO / sun-shadow / lighting /
    // resolve stages DISPATCH from. Runs right after the per-axis stores (the axis
    // distance canvases are fully written + image-barrier'd inside
    // dispatchPerAxisCanvases). Borrows slots 25/26 transiently, then restores them
    // to the voxel single-canvas compaction buffers (STAGE_1 rebinds those sticky).
    void compactPerAxisCells(C_PerAxisTrixelCanvases &axes) {
        Buffer *cellCompacted = axes.cellCompacted_.second;
        Buffer *cellIndirect = axes.cellIndirect_.second;
        if (cellCompacted == nullptr || cellIndirect == nullptr) {
            return;
        }
        // Sub-scope — after the early-return so the row only samples
        // when the dispatches actually run.
        GpuSubStageScope compactScope("perAxisCellCompact");
        IR_PROFILE_SCOPE("vs1_pa_cells");
        const ivec2 axisSize = axes.size_;
        const int regionStride = axes.cellRegionStride_;

        // Reset each axis's 256 B indirect region to zero (clears instanceCount and
        // the compute-indirect dispatch dims), then set the fixed draw-command
        // indexCount. The compaction atomic-appends instanceCount; the finalize
        // pass writes the dispatch dims from the final count.
        const std::size_t cellIndirectBytes =
            static_cast<std::size_t>(C_PerAxisTrixelCanvases::kAxisCount) *
            kPerAxisCellIndirectStrideBytes;
        IRRender::resetBufferFromSeed(
            axes.cellIndirectReset_.second,
            cellIndirect,
            0,
            cellIndirectBytes
        );

        cellCompactProgram_->use();
        const int groupsX = IRMath::divCeil(axisSize.x, kPerAxisCellCompactGroupSize);
        const int groupsY = IRMath::divCeil(axisSize.y, kPerAxisCellCompactGroupSize);
        for (int axis = 0; axis < C_PerAxisTrixelCanvases::kAxisCount; ++axis) {
            cellCompacted->bindRange(
                BufferTarget::SHADER_STORAGE,
                kBufferIndex_PerAxisCellCompacted,
                static_cast<std::ptrdiff_t>(axis) * regionStride *
                    static_cast<int>(sizeof(std::uint32_t)),
                static_cast<size_t>(regionStride) * sizeof(std::uint32_t)
            );
            cellIndirect->bindRange(
                BufferTarget::SHADER_STORAGE,
                kBufferIndex_PerAxisCellIndirect,
                static_cast<std::ptrdiff_t>(axis) * kPerAxisCellIndirectStrideBytes,
                kPerAxisCellIndirectStrideBytes
            );
            axes.axes_[axis]
                .distances_.second->bindAsImage(0, TextureAccess::READ_ONLY, TextureFormat::R32I);
            IRRender::device()->dispatchCompute(groupsX, groupsY, 1);
        }
        // Make each axis's occupied count (instanceCount) visible to the finalize.
        IRRender::device()->memoryBarrier(BarrierType::SHADER_STORAGE);
        finalizePerAxisDispatchArgs(axes);

        // Restore 25/26 to the voxel single-canvas compaction buffers (STAGE_1's
        // next-frame compact relies on those sticky binds). Downstream per-axis
        // consumers rebind the cell buffers transiently themselves.
        compactedBuf_->bindBase(BufferTarget::SHADER_STORAGE, kBufferIndex_CompactedVoxelIndices);
        indirectBuf_->bindBase(BufferTarget::SHADER_STORAGE, kBufferIndex_IndirectDispatchParams);
        axes.storeCellsListed_ = true;
    }

    // Derive every per-axis compute-indirect grid from the counts as they
    // stand — each axis's occupied cells and the overflow lane's settled
    // entries — and publish the copy the indirect dispatches and draws read.
    // A cheap 3-thread pass (one axis per workgroup over the whole indirect
    // buffer), kept out of the compaction so its full-grid scan stays
    // barrier-free. Runs after the compaction and again once the lane has
    // settled; leaves slot 26 on the cell indirect buffer for the caller to
    // restore.
    void finalizePerAxisDispatchArgs(C_PerAxisTrixelCanvases &axes) {
        Buffer *cellIndirect = axes.cellIndirect_.second;
        cellFinalizeProgram_->use();
        cellIndirect->bindBase(BufferTarget::SHADER_STORAGE, kBufferIndex_PerAxisCellIndirect);
        axes.winnerIds_.second->bindRange(
            BufferTarget::SHADER_STORAGE,
            kBufferIndex_PerAxisResolveScratch,
            axes.ctrlOffsetBytes(),
            static_cast<std::size_t>(axes.entriesBaseUints_ - axes.ctrlBaseUints_) *
                sizeof(std::uint32_t)
        );
        IRRender::device()->dispatchCompute(C_PerAxisTrixelCanvases::kAxisCount, 1, 1);

        // The grids feed the following COMPUTE dispatches (SHADER_STORAGE);
        // every indirect dispatch and draw reads its arguments from the copy
        // published here (BUFFER_UPDATE, then COMMAND).
        IRRender::device()->memoryBarrier(BarrierType::SHADER_STORAGE);
        IRRender::publishIndirectArgs(
            cellIndirect,
            0,
            axes.cellIndirectArgs_.second,
            0,
            static_cast<std::size_t>(C_PerAxisTrixelCanvases::kAxisCount) *
                kPerAxisCellIndirectStrideBytes
        );
        axes.winnerIds_.second->bindBase(
            BufferTarget::SHADER_STORAGE,
            kBufferIndex_PerAxisResolveScratch
        );
    }

    // Decide whether this frame's overflow append rejects against an occluder
    // prepass, and derive the scatter placement it tests at. It can when the
    // composite that draws the lane is registered: the prepass borrows its
    // program, quad, frame-data buffer and framebuffer. The pyramid is sized
    // either way, since the append kernel declares it.
    void resolveOverflowRejection() {
        overflowRejectionReady_ = false;
        mainFramebuffer_ = nullptr;
        if (perAxisCanvases_ == nullptr) {
            return;
        }
        C_PerAxisTrixelCanvases &axes = *perAxisCanvases_;
        axes.scatterPlacementDerived_ = false;
        axes.scatterPlacementTested_ = false;
        if (!axes.isAllocated()) {
            return;
        }
        if (findSystem(TRIXEL_TO_FRAMEBUFFER) == kNullSystemId) {
            axes.ensureOccluderPyramid(ivec2(1, 1));
            return;
        }
        if (scatterProgram_ == nullptr) {
            scatterProgram_ = IRRender::getNamedResource<ShaderProgram>("PerAxisScatterProgram");
            quadVao_ = IRRender::getNamedResource<VAO>("QuadVAO");
            scatterFrameBuf_ = IRRender::getNamedResource<Buffer>("TrixelToFramebufferFrameData");
        }
        mainFramebuffer_ = &IREntity::getComponent<C_TrixelCanvasFramebuffer>("mainFramebuffer");
        axes.scatterPlacement_ = IRPrefab::PerAxisCanvas::mainCanvasScatterPlacement(axes.size_);
        axes.scatterPlacementDerived_ = true;
        axes.ensureOccluderPyramid(ivec2(axes.scatterPlacement_.framebufferResolution_));

        // The occluders are the faces that hold a store cell at this point;
        // the test is sound only if the composite still draws each of them.
        // Lighting and fog rewrite a cell's colour and keep its alpha, so they
        // do. The glitch pass can blank a cell, so a frame with a glitch
        // subject keeps every cardinal loser.
        const bool storeCellsMayBlank = findSystem(TRIXEL_GLITCH) != kNullSystemId &&
                                        IREntity::countComponents<C_GlitchSubject>() > 0;
        if (overflowRejectionDisabled_ || storeCellsMayBlank) {
            logFirstRejectionVerdict(
                overflowRejectionDisabled_ ? "off (disabled)" : "off (glitch subject)"
            );
            return;
        }
        // The composite found the camera written after this system on a recent
        // frame: a face tested at this placement could be drawn at another.
        if (axes.rejectionStandDownFrames_ > 0) {
            --axes.rejectionStandDownFrames_;
            logFirstRejectionVerdict("off (stand-down)");
            return;
        }
        axes.scatterPlacementTested_ = true;
        overflowRejectionReady_ = true;
        logFirstRejectionVerdict("on");
    }

    // One line per run, on the first frame that could have rejected: a
    // fixture that opts out shows here that the opt-out preceded every
    // rejection pass.
    void logFirstRejectionVerdict(const char *verdict) {
        if (overflowRejectionVerdictLogged_) {
            return;
        }
        overflowRejectionVerdictLogged_ = true;
        IRE_LOG_INFO("Per-axis overflow rejection on the first rotating frame: {}", verdict);
    }

    // Draw the faces that won their store cells into the main framebuffer's
    // depth, through the scatter program at the placement the composite will
    // use, and reduce that depth to the occluder pyramid the append tests
    // against. Every one of those faces is drawn again by the composite, at the
    // same position, so the prepass depth at a pixel is never nearer than the
    // composite's. TRIXEL_TO_FRAMEBUFFER clears the framebuffer before it draws,
    // so nothing of the prepass reaches the image, and re-uploads its
    // frame-data buffer before every draw, so the placement written into it
    // here does not outlive the prepass. Borrows slot 25 and texture slots 0
    // to 2, which the append rebinds.
    void buildOverflowOccluders(C_PerAxisTrixelCanvases &axes) {
        const IRComponents::PerAxisScatterPlacement &placement = axes.scatterPlacement_;
        FrameDataTrixelToFramebuffer frame{};
        placement.applyTo(frame);
        frame.scatterFbResolution_ = vec4(placement.framebufferResolution_, 0.0f, 0.0f);
        scatterFrameBuf_->subData(0, sizeof(frame), &frame);

        mainFramebuffer_->bindFramebuffer();
        mainFramebuffer_->clear();
        quadVao_->bind();
        scatterProgram_->use();
        IRRender::device()->setPolygonMode(PolygonMode::FILL);
        Buffer *cellCompacted = axes.cellCompacted_.second;
        const int regionStride = axes.cellRegionStride_;
        for (int axis = 0; axis < C_PerAxisTrixelCanvases::kAxisCount; ++axis) {
            const C_PerAxisTrixelCanvases::AxisTextures &tex = axes.axes_[axis];
            tex.colors_.second->bind(0);
            tex.distances_.second->bind(1);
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
                axes.cellIndirectArgs_.second,
                static_cast<std::ptrdiff_t>(axis) * kPerAxisCellIndirectStrideBytes
            );
        }
        mainFramebuffer_->framebuffer_.second->unbind();
        IRRender::device()->memoryBarrier(BarrierType::ALL);

        occluderReduceProgram_->use();
        mainFramebuffer_->getTextureDepth().bind(0);
        axes.occluderPyramid_.second
            ->bindAsImage(1, TextureAccess::WRITE_ONLY, TextureFormat::R32I);
        const ivec2 targetSize = axes.occluderTargetSize_;
        constexpr int kReduceBlock = 1 << C_PerAxisTrixelCanvases::kOccluderLevels;
        IRRender::device()->dispatchCompute(
            IRMath::divCeil(targetSize.x, kReduceBlock),
            IRMath::divCeil(targetSize.y, kReduceBlock),
            1
        );
        IRRender::device()->memoryBarrier(BarrierType::SHADER_IMAGE_ACCESS);
    }

    // Refine the frustum mask using this frame's complete depth pass. Only
    // fully-visible NONE chunks use the CPU iso/depth bounds; subdivided
    // voxels use the shader's micro-cell hull instead.
    void dispatchChunkOcclusion(
        C_VoxelPool &voxelPool, const C_TriangleCanvasTextures &canvas, const IsoBounds2D &visibleVp
    ) {
        const int mipCount = canvas.hiZMipCount();
        if (mipCount <= 0)
            return;
        const auto &bounds = voxelPool.getChunkBounds();
        const int chunkCount = static_cast<int>(bounds.size());
        if (chunkCount == 0)
            return;
        IR_ASSERT(
            chunkCount <= maxPoolChunks_,
            "dispatchChunkOcclusion: chunkCount {} exceeds query-buffer capacity {}",
            chunkCount,
            maxPoolChunks_
        );

        // iso -> canvas pixel exactly as stage 1 at NONE mode
        // (effectiveTrixelSubdivisionScale == 1): canvasPixel =
        // trixelCanvasOffsetZ1 + floor(cameraIso) + isoPos.
        const ivec2 frameOffset =
            frameData_.trixelCanvasOffsetZ1_ + ivec2(IRMath::floor(frameData_.cameraTrixelOffset_));

        chunkOcclusionScratch_.assign(chunkCount + 1, ChunkOcclusionQuery{});
        chunkOcclusionScratch_[0].pixelMin_ = ivec2(chunkCount, mipCount);

        constexpr float kNoDepth = std::numeric_limits<float>::max();
        // Stage 1 rounds each source axis before projection and its face hull
        // reaches two pixels below the rounded origin. Include both reaches
        // before selecting and sampling the Hi-Z level.
        constexpr ivec2 kRasterMaxPad{1, 4};
        for (int c = 0; c < chunkCount; ++c) {
            const ChunkBounds &cb = bounds[c];
            ChunkOcclusionQuery &q = chunkOcclusionScratch_[c + 1];
            // Eligible only when the chunk has live voxels with a tracked depth
            // AND its iso AABB sits fully inside the VISIBLE viewport — never an
            // off-screen shadow feeder (which lives in the wider swept viewport).
            const bool hasVoxels = cb.isoMin_.x <= cb.isoMax_.x && cb.minDepth_ < kNoDepth;
            const bool fullyVisible =
                hasVoxels && !voxelPool.chunkHasGpuTransforms(static_cast<std::size_t>(c)) &&
                cb.isoMin_.x >= visibleVp.min_.x && cb.isoMin_.y >= visibleVp.min_.y &&
                cb.isoMax_.x <= visibleVp.max_.x && cb.isoMax_.y <= visibleVp.max_.y;
            if (fullyVisible) {
                q.pixelMin_ = frameOffset + ivec2(IRMath::floor(cb.isoMin_));
                q.pixelMax_ = frameOffset + ivec2(IRMath::ceil(cb.isoMax_)) + kRasterMaxPad;
                // Encode the chunk's nearest depth like trixelDistances at NONE
                // mode (encodeDepthWithFace: rawDepth * kDepthEncodeShift,
                // flip 0, face slot 0).
                q.encodedNearest_ = static_cast<std::int32_t>(cb.minDepth_) * kDepthEncodeShift;
                q.eligible_ = 1;
            }
        }

        chunkOcclusionQueryBuf_->subData(
            0,
            chunkOcclusionScratch_.size() * sizeof(ChunkOcclusionQuery),
            chunkOcclusionScratch_.data()
        );

        occlusionProgram_->use();
        chunkOcclusionQueryBuf_->bindBase(
            BufferTarget::SHADER_STORAGE,
            kBufferIndex_CompactedVoxelIndices
        );
        // chunkVisBuf_ stays bound at kBufferIndex_ChunkVisibility (24). Bind the
        // Hi-Z downsampled levels [0, mipCount) as sampled images; surplus sampler
        // slots get the coarsest level (never sampled — mip selection clamps).
        for (int u = 0; u < kChunkOcclusionMaxHiZLevels; ++u) {
            const auto *mip = canvas.getHiZMip(IRMath::min(u, mipCount - 1));
            mip->bind(u);
        }

        // Matches local_size_x in c_chunk_occlusion_cull.{glsl,metal}.
        constexpr int kOcclusionLocalSize = 64;
        const ivec2 grid =
            voxelDispatchGridForCount(IRMath::divCeil(chunkCount, kOcclusionLocalSize));
        IRRender::device()->dispatchCompute(grid.x, grid.y, 1);
        IRRender::device()->memoryBarrier(BarrierType::SHADER_STORAGE);

        // Restore the compacted-index buffer on slot 25 for the compact pass.
        compactedBuf_->bindBase(BufferTarget::SHADER_STORAGE, kBufferIndex_CompactedVoxelIndices);
    }

    // Brings the fog texture up to date with the field before the column cull
    // below and the later FOG_TO_TRIXEL post-process read it: drains the
    // field's pending field chunks, re-expands those inside the window (and
    // the strip a window move exposes), uploads one rectangle per run and
    // evicts regions the move left behind. The origin lanes of `observers_`
    // are written here, before the frame's observer uploads, so every tap
    // indexes the texture contents uploaded alongside them. The first gather
    // (and the first after `clearAll`) uploads the whole window; a second call
    // in the same frame finds nothing pending and uploads nothing.
    void gatherFogWindow(C_CanvasFogOfWar &fog, ivec2 canvasSize) {
        IR_PROFILE_SCOPE("fogWindowGather");
        IRRender::ScopedCpuPhaseTimer phaseTimer{IRRender::fogWindowGatherTiming().gather_};
        const IRMath::ivec2 origin =
            IRPrefab::Fog::detail::cameraWindowOrigin(fog.windowEdge_, canvasSize);
        Texture2D *texture = fog.getTexture();
        IRPrefab::Fog::detail::gatherWindow(
            *fog.field_,
            fog.windowOrigin_,
            origin,
            fog.windowEdge_,
            fogGather_,
            [texture](
                const IRPrefab::Fog::detail::WindowUploadRect &rect,
                std::span<const IRPrefab::Fog::FogWindowTexel> texels
            ) {
                texture->subImage2D(
                    rect.texel_.x,
                    rect.texel_.y,
                    rect.size_.x,
                    rect.size_.y,
                    PixelDataFormat::RG_INTEGER,
                    PixelDataType::UINT32,
                    texels.data()
                );
            }
        );
        fog.observers_.windowOriginX_ = origin.x;
        fog.observers_.windowOriginY_ = origin.y;
    }

    // Lazily (re)allocate the cardinal winner buffer to cover @p canvasSize.
    // Grow-only: canvas sizes are static per scene, so this fires at
    // most a handful of times per run; lattice (unflagged) scenes never call
    // it and allocate nothing. Standard destroy-then-create keeps the Metal
    // sticky binding tables scrubbed because the Buffer destructor untracks them;
    // never hand-roll a raw MTLBuffer here.
    void ensureCardinalWinnerCapacity(ivec2 canvasSize) {
        const std::size_t bytes = static_cast<std::size_t>(canvasSize.x) *
                                  static_cast<std::size_t>(canvasSize.y) * sizeof(std::uint32_t);
        if (cardinalWinner_.second != nullptr && bytes <= cardinalWinnerBytes_) {
            return;
        }
        if (cardinalWinner_.second != nullptr) {
            IRRender::destroyResource<Buffer>(cardinalWinner_.first);
        }
        cardinalWinner_ = IRRender::createResource<Buffer>(
            nullptr,
            bytes,
            BUFFER_STORAGE_DYNAMIC,
            BufferTarget::SHADER_STORAGE,
            kBufferIndex_PerAxisResolveScratch
        );
        cardinalWinnerBytes_ = bytes;
    }

    // Pending slots drain whether or not stage timing is on, so re-enabling
    // it never records a sample from before the toggle.
    void readCullStats(const Buffer &slotBuffer, const CullStatsProducer &producer) {
        if (!gpuStageTiming().enabled_) {
            return;
        }
        IR_PROFILE_SCOPE("vs1_cull_readback");
        std::uint32_t visible = 0;
        std::uint32_t feeder = 0;
        std::uint32_t axisEntries = 0;
        if (producer.perAxis_) {
            for (int axis = 0; axis < C_PerAxisTrixelCanvases::kAxisCount; ++axis) {
                VoxelIndirectDispatchParams region{};
                slotBuffer.getSubData(
                    static_cast<std::ptrdiff_t>(axis) * kPerAxisSsboAlignBytes,
                    sizeof(VoxelIndirectDispatchParams),
                    &region
                );
                axisEntries += region.visibleCount;
                if (axis == 0) {
                    visible = region.uniqueVisibleCount;
                }
            }
        } else {
            VoxelIndirectDispatchParams visibleParams{};
            slotBuffer.getSubData(0, sizeof(VoxelIndirectDispatchParams), &visibleParams);
            visible = visibleParams.visibleCount;
            if (producer.winners_) {
                voxelCullAccumulator().recordWinners(visibleParams.winningVoxelCount, visible);
            }
            VoxelIndirectDispatchParams feederParams{};
            slotBuffer.getSubData(
                static_cast<std::ptrdiff_t>(kPerAxisSsboAlignBytes),
                sizeof(VoxelIndirectDispatchParams),
                &feederParams
            );
            feeder = feederParams.visibleCount;
        }
        IR_ASSERT(
            static_cast<std::uint64_t>(visible) + feeder <= producer.poolSlots_,
            "Unique compact survivors exceed the producing pool slot count"
        );
        gpuStageTiming().visibleVoxelCount_ = visible;
        gpuStageTiming().totalVoxelCount_ = producer.poolSlots_;
        gpuStageTiming().axisEntryCount_ = axisEntries;
        gpuStageTiming().feederVoxelCount_ = feeder;
        gpuStageTiming().sunFaceAdmittedVoxelCount_ = producer.sunFaceAdmitted_;
        voxelCullAccumulator()
            .record(visible, producer.poolSlots_, feeder, axisEntries, producer.sunFaceAdmitted_);
    }

    void tick(
        IREntity::EntityId entity,
        C_VoxelPool &voxelPool,
        C_TriangleCanvasTextures &triangleCanvasTextures,
        const C_CanvasLocalRotation &canvasLocalRotation
    ) {
        // CPU whole-tick timing is recorded here because this system is not
        // tagged for the per-system GpuStageTimingObserver. This preserves
        // the HUD's / auto-profile's `voxelStage1` CPU number. Note the
        // intentional asymmetry the sub-attribution introduces: CPU `voxelStage1`
        // stays the WHOLE per-canvas tick, while GPU `voxelStage1` now measures
        // only the stage-1 dispatch (the compact / clear / stage-2 GPU costs
        // moved to their own sub-rows).
        IR_PROFILE_SCOPE("voxelStage1");
        const int liveVoxelCount = voxelPool.getLiveVoxelCount();
        // Folds the pool's cull-bound rebuilds and write notifications into
        // this frame's witness on every exit, so the slots this tick rebuilds
        // and the writes it consumed count in its own frame.
        struct CullRebuildWitness {
            C_VoxelPool &pool_;
            ~CullRebuildWitness() {
                const C_VoxelPool::CullRebuildCounters rebuilt = pool_.consumeCullRebuildCounters();
                renderRunWitness().frameCullSlots_ += rebuilt.cardinalSlots_ + rebuilt.worldSlots_;
                renderRunWitness().frameCullWholeCacheSlots_ += rebuilt.wholeCacheSlots_;
                renderRunWitness().frameCullWriteNotifications_ += rebuilt.writeNotifications_;
            }
        } cullRebuildWitness{voxelPool};

        // Per-frame canvas clear runs unconditionally — every downstream
        // writer (shapes, stateless/GPU particles, text overlays, lighting)
        // assumes the canvas color + distance + entity-id textures start
        // each frame at their clear values. Gating the clear on
        // `liveVoxelCount > 0` smeared frame-over-frame content for any
        // canvas with a voxel pool but zero live voxels (e.g. the
        // stateless-particles demo, any pure-shape or pure-particle scene).
        // Keep this above the early-return so an empty voxel pool no
        // longer dictates whether the canvas refreshes.
        {
            IR_PROFILE_SCOPE("vs1_clear");
            IRRender::GpuSubStageScope gpuScope("canvasClear");
            clearCanvasAndDistances(entity, triangleCanvasTextures);
            triangleCanvasTextures.renderedSampleLayout_ = TrixelSampleLayout::RECTANGULAR;
            triangleCanvasTextures.renderedSubdivisions_ = 0;
            triangleCanvasTextures.renderedCellOffset_ = vec3(0.0f);
        }

        // Fog-of-war column cull: resolve this canvas's optional fog
        // texture and flush any pending CPU edit to the GPU BEFORE the
        // early-return below, so a pure-SDF fog scene (no live voxels) still
        // uploads current fog for FOG_TO_TRIXEL's explored/unexplored masking.
        // `fog` is held for the compact-dispatch bind further down. The
        // getComponentOptional is on the iterating canvas — the accepted
        // per-canvas O(handful) pattern; same shape as LIGHTING_TO_TRIXEL's
        // C_CanvasSunShadow + C_CanvasLightVolume lookups (line 143-144), not
        // the per-voxel getComponent footgun.
        C_CanvasFogOfWar *fog = nullptr;
        {
            auto fogOpt = IREntity::getComponentOptional<C_CanvasFogOfWar>(entity);
            if (fogOpt.has_value()) {
                fog = fogOpt.value();
                gatherFogWindow(
                    *fog,
                    IRPrefab::CanvasCoverage::logicalSize(entity, triangleCanvasTextures.size_)
                );
            }
        }

        if (liveVoxelCount == 0)
            return;

        // A canvas with its own camera holds no world-space geometry, so it
        // never moves the shared world cull viewport.
        const C_CanvasCamera *canvasCamera = canvasCameraOrNull(entity);
        if (canvasCamera == nullptr) {
            IRRender::updateCullViewport(
                *cullViewport_,
                IRRender::getEffectiveCameraIso(),
                IRRender::getCameraZoom(),
                IRPrefab::CanvasCoverage::logicalSize(entity, triangleCanvasTextures.size_)
            );
        }

        buildVoxelFrameData(
            frameData_,
            triangleCanvasTextures,
            liveVoxelCount,
            canvasLocalRotation,
            canvasCamera
        );

        // Canvas density is bounded by its projected pool extent. The composite
        // compensates using renderedSubdivisions_, so zoom changes display size
        // without overflowing the fixed texture. A canvas with its own camera
        // is a window onto its pool: its density follows that camera's zoom and
        // content past the canvas edge clips.
        if (canvasLocalRotation.isDetached() && canvasCamera == nullptr) {
            int cap = IRPrefab::DetachedRevoxelize::subdivisionCap(
                triangleCanvasTextures.size_,
                voxelPool.getVoxelPoolSize3D()
            );
            if (!canvasLocalRotation.reVoxelize_) {
                // The enclosing sphere keeps this cap invariant under rotation.
                const float diameter = IRMath::length(vec3(voxelPool.getVoxelPoolSize3D()));
                const vec2 footprint = diameter * vec2(IRMath::sqrt(2.0f), IRMath::sqrt(6.0f));
                const vec2 densityLimit = (vec2(triangleCanvasTextures.size_) - vec2(4.0f)) /
                                          IRMath::max(footprint, vec2(1.0f));
                cap = IRMath::max(
                    1,
                    static_cast<int>(IRMath::floor(IRMath::min(densityLimit.x, densityLimit.y)))
                );
            }
            frameData_.voxelRenderOptions_.y =
                IRMath::clamp(frameData_.voxelRenderOptions_.y, 1, cap);
        }

        // Publish the sub this canvas actually rastered at so the detached
        // composite can rescale this canvas's model-frame depth into the shared
        // framebuffer depth units. For the main
        // world canvas this is the un-capped global effSub; for a capped
        // re-voxelize canvas it is the reduced value. Stamped for every voxel
        // canvas (the main canvas's value is simply never read by the detached
        // composite).
        triangleCanvasTextures.renderedSubdivisions_ = frameData_.voxelRenderOptions_.y;
        triangleCanvasTextures.renderedSampleLayout_ =
            canvasLocalRotation.isDetached() &&
                    triangleCanvasTextures.sampleLayout_ == TrixelSampleLayout::LOCAL_TRIANGLES
                ? TrixelSampleLayout::LOCAL_TRIANGLES
                : TrixelSampleLayout::RECTANGULAR;

        // No-priority perf fast-path. Publish whether any voxel in this
        // canvas's pool carries a non-zero per-trixel priority, maintained
        // push-at-mutation on the pool (O(1) read, no per-voxel scan). The
        // finalization gather (TRIXEL_TO_FRAMEBUFFER) and the detached composite
        // (ENTITY_CANVAS_TO_FRAMEBUFFER) forward it into the shader's UBO to gate
        // the per-fragment entity-id decode read. Covers the re-voxelize path too:
        // the private pool inherits its source set's priority via
        // changeVoxelPriority*, so a rotating priority solid still stamps 1.
        triangleCanvasTextures.anyPerTrixelPriority_ = voxelPool.hasPerTrixelPriority() ? 1 : 0;

        // Detached re-voxelize fill mode. The rotating INVERSE path dispatches
        // over the destination-cell cube and the GPU authors
        // position + color + active for those slots, so the shared compact + frame
        // `voxelCount` walk D dest slots (not the source count) and the CPU
        // color/active uploads below are skipped. At identity, the source path
        // runs and preserves the non-rotating output — except for a pool
        // hosting cell groups, whose sets are posed independently of the canvas
        // rotation and so always resample.
        C_DetachedRevoxelizeBuffer *revoxBuffer =
            canvasLocalRotation.reVoxelize_ ? lookupDetachedRevoxelizeBuffer(entity) : nullptr;
        const bool revoxInverse = revoxBuffer != nullptr && revoxBuffer->isAllocated() &&
                                  revoxBuffer->destCount_ > 0 &&
                                  (voxelPool.hostsCellGroups() ||
                                   canvasLocalRotation.rotation_ != vec4(0.0f, 0.0f, 0.0f, 1.0f));
        const int effectiveVoxelCount = revoxInverse ? revoxBuffer->destCount_ : liveVoxelCount;
        frameData_.voxelCount_ = effectiveVoxelCount;
        const bool sourceFaceDisplay =
            canvasLocalRotation.isDetached() && !canvasLocalRotation.reVoxelize_ &&
            triangleCanvasTextures.sampleLayout_ != TrixelSampleLayout::RECTANGULAR;
        if (sourceFaceDisplay) {
            const std::size_t capacity =
                static_cast<std::size_t>(IRMath::max(effectiveVoxelCount, 1)) * 3;
            if (capacity > triangleCanvasTextures.sourceFaceCapacity_) {
                if (triangleCanvasTextures.sourceFaces_.second != nullptr)
                    IRRender::destroyResource<Buffer>(triangleCanvasTextures.sourceFaces_.first);
                triangleCanvasTextures.sourceFaces_ = IRRender::createResource<Buffer>(
                    nullptr,
                    sizeof(SourceVoxelFaceHeader) + capacity * sizeof(SourceVoxelFace),
                    BUFFER_STORAGE_DYNAMIC,
                    BufferTarget::SHADER_STORAGE,
                    kBufferIndex_SourceVoxelFaces
                );
                triangleCanvasTextures.sourceFaceCapacity_ = capacity;
                if (triangleCanvasTextures.sourceFaceOrder_.second != nullptr)
                    IRRender::destroyResource<Buffer>(
                        triangleCanvasTextures.sourceFaceOrder_.first
                    );
                IR_ASSERT(
                    capacity <= (std::size_t{1} << 29),
                    "source face order exceeds shader capacity"
                );
                const auto orderCapacity = IRMath::nextPowerOfTwo(
                    IRMath::max(static_cast<std::uint32_t>(capacity), std::uint32_t{2048})
                );
                triangleCanvasTextures.sourceFaceOrder_ = IRRender::createResource<Buffer>(
                    nullptr,
                    (std::size_t{128} + std::size_t{kFaceSortRecordWords} * orderCapacity) *
                        sizeof(std::uint32_t),
                    BUFFER_STORAGE_DYNAMIC,
                    BufferTarget::SHADER_STORAGE,
                    kBufferIndex_PerAxisResolveScratch
                );
                triangleCanvasTextures.sourceFaceOrderCapacity_ = orderCapacity;
            }
            const SourceVoxelFaceHeader drawArgs{};
            triangleCanvasTextures.sourceFaces_.second->subData(0, sizeof(drawArgs), &drawArgs);
            triangleCanvasTextures.sourceFaceOrder_.second->subData(0, sizeof(drawArgs), &drawArgs);
            triangleCanvasTextures.sourceFaceRotation_ = canvasLocalRotation.rotation_;
            triangleCanvasTextures.renderedSampleLayout_ = TrixelSampleLayout::SOURCE_FACES;
            frameData_.isDetachedCanvas_ = 2.0f;
            voxelActiveMaskBuf_->bindBase(
                BufferTarget::SHADER_STORAGE,
                kBufferIndex_VoxelActiveMask
            );
        }

        const int renderMode = frameData_.voxelRenderOptions_.x;
        const int effectiveSub = frameData_.voxelRenderOptions_.y;
        if (canvasLocalRotation.isDetached() && revoxBuffer != nullptr) {
            const float density = static_cast<float>(renderMode == 0 ? 1 : effectiveSub);
            const vec3 anchor = revoxBuffer->anchor_;
            triangleCanvasTextures.renderedCellOffset_ =
                anchor - vec3(roundVec3HalfUp(anchor * density)) / density;
        }

        // The world camera's density only: a canvas with its own camera would
        // otherwise flip this change log every frame.
        if (canvasCamera == nullptr &&
            (renderMode != previousRenderMode_ || effectiveSub != previousEffectiveSubdivisions_)) {
            const vec2 zoom = IRRender::getCameraZoom();
            IRE_LOG_INFO(
                "Voxel render mode={}, base_subdivisions={}, zoom={}, "
                "effective_subdivisions={}",
                renderMode,
                IRRender::getVoxelRenderSubdivisions(),
                IRMath::max(zoom.x, zoom.y),
                effectiveSub
            );
            previousRenderMode_ = renderMode;
            previousEffectiveSubdivisions_ = effectiveSub;
        }

        // Both raster and finite-face shadow-feeder params are resolved once
        // per frame in beginTick, so no C_LightSource archetype scan runs per
        // entity; shadowFeederCullViewport reuses them at both margins.
        const IRRender::CullViewportState &cull = cullViewport_->viewport_;
        const IsoBounds2D chunkVp = IRPrefab::SunShadow::shadowFeederCullViewport(
            kCullChunkMargin,
            shadowFeederParams_,
            cull
        );
        const CardinalIndex chunkCardinal = IRMath::rasterYawCardinalIndex(frameData_.rasterYaw_);
        // Smooth camera Z-yaw: while rotating (residual yaw != 0,
        // i.e. the per-axis canvases are active), project the chunk-visibility
        // gate with the same continuous yaw the per-axis scatter raster uses, so
        // off-center chunks aren't dropped by the cardinal snap. residual == 0
        // keeps the byte-identical cardinal path. residualYaw_ is deadbanded at
        // its source (Camera::computeYawSplit / kResidualYawDeadband), so
        // this `!= 0` path-select predicate matches the per-axis allocation gate
        // exactly, preventing a near-cardinal residual from freeing textures
        // while this path still reads them.
        const bool rotating = IRRender::isSpatialViewEnabled() || frameData_.residualYaw_ != 0.0f;
        const IsoBounds2D sunFaceChunkVp = IRPrefab::SunShadow::sunFaceMaskViewport(
            cull.isoViewport(kCullChunkMargin),
            sunFaceFeederParams_,
            chunkCardinal,
            rotating,
            frameData_.visualYaw_
        );
        std::uint32_t admittedChunkCount = 0;
        std::uint32_t sunFaceAdmittedCount = 0;
        if (revoxInverse || canvasLocalRotation.isDetached()) {
            // Model-space canvas domain: EVERY detached canvas (forward-scatter
            // and re-voxelize alike, at any rotation) rasters its pool in its
            // own model-space canvas (camera pan/yaw zeroed), so the
            // camera-space chunk viewport does not apply — panning the camera
            // must not cull a detached solid out of its own canvas.
            // Mark every chunk visible; a detached pool is at most a handful of
            // chunks. The revoxInverse dest-cell domain additionally
            // needs this because rebuildChunkBounds keys chunks by SOURCE slot,
            // which no longer matches the dest-slot domain the compact walks.
            const int chunkWords = IRMath::divCeil(effectiveVoxelCount, IRRender::kVoxelChunkSize);
            admittedChunkCount = static_cast<std::uint32_t>(chunkWords);
            if (static_cast<int>(allVisibleChunkScratch_.size()) < chunkWords) {
                allVisibleChunkScratch_.resize(chunkWords, 1u);
            }
            chunkVisBuf_->subData(
                0,
                static_cast<std::size_t>(chunkWords) * sizeof(std::uint32_t),
                allVisibleChunkScratch_.data()
            );
            sunFaceAdmittedCount = uploadSunFaceChunkMask(
                allVisibleChunkScratch_.data(),
                static_cast<std::size_t>(chunkWords),
                admittedChunkCount,
                effectiveVoxelCount
            );
        } else {
            const bool spatial = IRRender::isSpatialViewEnabled();
            const auto view = spatial
                                  ? IRMath::orthographicViewBasis(frameData_.cameraViewRotation_)
                                  : IRMath::OrthographicViewBasis{};
            const auto &uploadMask = buildChunkVisibilityMask(
                voxelPool,
                chunkVp,
                chunkCardinal,
                rotating,
                frameData_.visualYaw_,
                spatial ? &view : nullptr,
                admittedChunkCount
            );
            chunkVisBuf_->subData(0, uploadMask.size() * sizeof(std::uint32_t), uploadMask.data());
            if (voxelFaceBaker_ != nullptr) {
                std::uint32_t sunFaceAdmittedChunkCount = 0;
                const auto &sunFaceMask = buildChunkVisibilityMask(
                    voxelPool,
                    sunFaceChunkVp,
                    chunkCardinal,
                    rotating,
                    frameData_.visualYaw_,
                    spatial ? &view : nullptr,
                    sunFaceAdmittedChunkCount
                );
                sunFaceAdmittedCount = uploadSunFaceChunkMask(
                    sunFaceMask.data(),
                    sunFaceMask.size(),
                    sunFaceAdmittedChunkCount,
                    effectiveVoxelCount
                );
            }
        }

        constexpr int kGpuMargin = 4;
        // Read once up front: the world path uploads it as visibleIsoBounds_
        // and the (world-only) occlusion pre-pass below reuses it.
        const IsoBounds2D visibleVp = cull.isoViewport(kGpuMargin);
        // Whether this canvas has an off-screen shadow-feeder ring this frame —
        // the condition for the Metal scratch resolve after the feeder dispatch
        // below. Resolved here because both boxes are in scope only here.
        bool shadowFeederRing = false;
        if (canvasLocalRotation.isDetached()) {
            // Model-space canvas domain (same rationale as the chunk mask
            // above): the camera-space per-voxel cull viewport does not apply
            // to a detached canvas — its content coordinates are model-local
            // and everything the canvas can hold is "visible" (writes past the
            // canvas edge already clip at isInsideCanvas). Cover the full
            // canvas span so no pan/zoom camera state can cull the solid; the
            // visible bounds match so stage 2's depth-only
            // feeder skip stays inert for detached content.
            const ivec2 canvasSpan = triangleCanvasTextures.size_;
            frameData_.cullIsoMin_ = -canvasSpan;
            frameData_.cullIsoMax_ = canvasSpan;
            frameData_.visibleIsoBounds_ = ivec4(-canvasSpan, canvasSpan);
        } else {
            const IsoBounds2D gpuVp = IRPrefab::SunShadow::shadowFeederCullViewport(
                kGpuMargin,
                shadowFeederParams_,
                cull
            );
            frameData_.cullIsoMin_ = ivec2(IRMath::floor(gpuVp.min_));
            frameData_.cullIsoMax_ = ivec2(IRMath::ceil(gpuVp.max_));
            // Depth-only shadow-feeder path: the SAME viewport at the same
            // margin BEFORE shadowFeederCullViewport widened it toward the sun. A
            // voxel inside gpuVp (it passed the compact cull) but outside this is an
            // off-screen shadow feeder — stage 2 skips its colour/entity-id taps.
            // When sun shadows are off the sweep is zero, so gpuVp == this and stage
            // 2 skips nothing (byte-identical). Same cull viewport the widened
            // form reads above, so the two boxes are derived consistently.
            frameData_.visibleIsoBounds_ =
                ivec4(ivec2(IRMath::floor(visibleVp.min_)), ivec2(IRMath::ceil(visibleVp.max_)));
            shadowFeederRing = IRPrefab::SunShadow::shadowFeederRingNonEmpty(gpuVp, visibleVp);
            frameShadowFeederRingNonEmpty_ |= shadowFeederRing;
            // gate instrument: the test-only classify pad, applied AFTER
            // the floor/ceil and to THIS box only. `gpuVp` (the cull box), the
            // Hi-Z window, and the `shadowFeederRingNonEmpty` guard above all
            // keep reading the unpadded values, which is what makes the pad
            // shadow-neutral: at SubdivisionMode::NONE `feederSubCap ==
            // subdivisions == 1`, so a voxel's stage-1 depth is identical on
            // either side of the classification and only stage 2's colour /
            // entity-id tap can change. Default 0 ⇒ this whole block is a
            // no-op and the frame data is bit-identical to a build without it.
            // Negative pads shrink the box and manufacture feeders out of
            // on-screen winners — the harness's liveness arm.
            if (feederClassifyPadIso_ != 0) {
                const int pad = feederClassifyPadIso_;
                frameData_.visibleIsoBounds_ += ivec4(-pad, -pad, pad, pad);
            }
        }

        // Recompact after the complete current-frame depth pass. Rotation,
        // detached rasters and revoxelized pools retain their existing paths.
        const int occlusionMipCount = triangleCanvasTextures.hiZMipCount();
        const bool occlusionCullActive = IRRender::getVoxelOcclusionCullEnabled() && !rotating &&
                                         revoxBuffer == nullptr &&
                                         !canvasLocalRotation.isDetached() && occlusionMipCount > 0;
        // The first compact admits every candidate for this frame's depth pass.
        frameData_.occlusionCullMipCount_ = 0;
        // Cap the shadow-feeder dispatch's strided micro-grid to
        // the sun-bake texel density so an off-screen caster's coarse trixel
        // depth still lands ≥1 sample per sun-map texel (no shadow holes).
        // feederPassTailBase_ is the effectiveVoxelCount the compact was
        // dispatched with (the top of the buffer feeders tail-grow down from).
        // Sun shadows off ⇒ sunDir_ is zero ⇒ cap == effSub AND the compact
        // classifies zero feeders, so the whole partition is inert
        // (byte-identical). The visible-vs-feeder selection is a compile-time
        // IR_FEEDER_PASS shader specialization, so there is no
        // per-dispatch feederPass_ flag to seed here — the feeder dispatch just
        // binds stage1FeederProgram_ (below).
        frameData_.feederSubCap_ = IRPrefab::SunShadow::feederSubCap(
            shadowFeederParams_.sunDir_,
            IRMath::rasterYawCardinalIndex(frameData_.rasterYaw_),
            frameData_.voxelRenderOptions_.y,
            cull
        );
        frameData_.feederPassTailBase_ = effectiveVoxelCount;

        // World fog source for the cut-section dispatch. A canvas
        // with its OWN fog (the main world canvas) cross-sections against it
        // directly; a WORLD-PLACED detached re-voxelize canvas has no fog of its
        // own, so it cross-sections against the MAIN canvas's world fog (resolved +
        // uploaded in beginTick). STAGE_1/STAGE_2 recover each detached voxel's
        // world column from detachedWorldReceive; the compact below keeps the
        // placeholder because its cull keys on the un-offset model column. Plain
        // octahedral DETACHED / per-axis / non-fog → null → the no-fog placeholder.
        const bool worldPlacedRevoxel = canvasLocalRotation.isDetached() &&
                                        canvasLocalRotation.reVoxelize_ &&
                                        canvasLocalRotation.worldPlaced_;
        C_CanvasFogOfWar *cutSectionFog =
            (fog != nullptr) ? fog : (worldPlacedRevoxel ? worldFog_ : nullptr);
        // Face selection reads whether the fog it selects against has a ceiling
        // as one uniform; the per-source scan runs here, once per canvas.
        frameData_.fogCeilingEnabled_.x =
            cutSectionFog != nullptr && IRPrefab::Fog::anyCeilingEnabled(cutSectionFog->observers_)
                ? 1
                : 0;
        frameDataBuf_->subData(0, sizeof(FrameDataVoxelToCanvas), &frameData_);

        // Voxel positions are uploaded via the pending-range queue populated by
        // `UPDATE_VOXEL_SET_CHILDREN` (`cpp-ecs.md` pending-list-flush rule).
        // Steady-state: queue empty for static entities → zero subData bytes/frame;
        // moving entities coalesce into runs. On a canvas switch the queue is
        // drained and the static-transform runs are re-seeded from the CPU mirror
        // (`flushStaticPositionRanges`). GPU-transformed slots are left intact —
        // `UPDATE_VOXEL_POSITIONS_GPU` already wrote their correct world positions
        // into binding 5 ahead of this stage, and re-uploading the CPU mirror
        // would clobber the prepass output with translation-only data.
        {
            IR_PROFILE_SCOPE("vs1_pos");
            // activation-only edits (activate/deactivate/carve/fillPlane/
            // reshape) change which voxels are live without queuing a position
            // range, so `positionsChanged` below misses them. Consume the pool's
            // active-mask-mutation signal here (every branch, so it never leaks to
            // a later frame) and OR it into the recompute trigger — otherwise a
            // voxel activated onto an already-occupied roundHalfUp cell leaves
            // `storeTiesPossible_` stale and the last-writer-wins cardinal race
            // this feature closes reappears for editor/carve/reveal workflows.
            const bool activeMaskChanged = voxelPool.consumeActiveMaskChanged();
            if (revoxBuffer != nullptr && revoxBuffer->isAllocated()) {
                // Detached re-voxelize: the GPU compute owns binding
                // 5 (and, in the inverse path, color + active) for this pool — fill
                // it from this frame's quat in place of flushStaticPositionRanges.
                // Every frame, since the quat changes. Mark this canvas as the last
                // uploader so a later switch to a CPU-owned canvas re-seeds binding
                // 5 from its mirror, and drop any (empty) pending ranges.
                dispatchReVoxelize(
                    *revoxBuffer,
                    voxelPool,
                    canvasLocalRotation,
                    liveVoxelCount,
                    revoxInverse
                );
                voxelPool.clearPendingPositionRanges();
                lastUploadedCanvas_ = entity;
                // One group authors unique integer dest cells, so no cardinal
                // tie is representable. Two groups can author the same cell
                // from different slots wherever their solids interpenetrate.
                voxelPool.storeTiesPossible_ = revoxInverse && revoxBuffer->groups_.size() > 1;
            } else if (lastUploadedCanvas_ != entity) {
                // Re-seed only static-transform voxel runs so the GPU-prepass
                // output (UPDATE_VOXEL_POSITIONS_GPU, binding 5) is preserved
                // for GPU-transformed slots across canvas switches.
                flushStaticPositionRanges(
                    voxelPool,
                    voxelPosBuf_,
                    liveVoxelCount,
                    positionUploadScratch_
                );
                voxelPool.clearPendingPositionRanges();
                lastUploadedCanvas_ = entity;
                // the re-seed is a position-content change for this
                // canvas — refresh the pool's cardinal tie-possibility signal.
                recomputeStoreTiesPossible(voxelPool, liveVoxelCount, tieScanCellScratch_);
            } else {
                const bool positionsChanged = !voxelPool.getPendingPositionRanges().empty();
                flushPendingPositionRanges(voxelPool, voxelPosBuf_, positionUploadScratch_);
                if (positionsChanged || activeMaskChanged) {
                    // positions moved OR an activation-only edit changed
                    // which voxels are live this frame — refresh the tie signal.
                    // Off-lattice content early-exits the scan on its first
                    // fractional component, so animating scenes pay near-zero
                    // here; the full duplicate scan runs only for all-integer
                    // content, which rarely re-flushes per frame. The active-mask
                    // arm fires only on a discrete edit to a resting set (a moving
                    // set already re-queues position ranges, so `positionsChanged`
                    // covers it) — no new per-frame recompute for animating scenes.
                    recomputeStoreTiesPossible(voxelPool, liveVoxelCount, tieScanCellScratch_);
                }
            }
        }
        // Record + active uploads are source-indexed (slot == source voxel). The
        // inverse-resample path authors both on the GPU per DEST slot
        // instead, so skip the CPU uploads there — they would clobber the GPU's
        // dest-cell color and the atomic-OR'd active bits with source-indexed data.
        if (!revoxInverse) {
            if (canvasLocalRotation.reVoxelize_) {
                IRPrefab::DetachedRevoxelize::detail::recomputeSourceFaceOccupancy(
                    voxelPool,
                    canvasLocalRotation.rotation_,
                    detachedFaceCells_,
                    detachedFaceOccupancy_
                );
            }
            uploadPoolRecords(voxelPool, entity, static_cast<std::size_t>(liveVoxelCount));
        } else {
            voxelPool.clearPendingRecordUploads();
            recordBufferCanvas_ = IREntity::kNullEntity;
        }
        syncEntityIds(
            voxelPool,
            liveVoxelCount,
            voxelEntityIdBuf_,
            voxelEntityIdBufCanvas_ == entity
        );
        voxelEntityIdBufCanvas_ = entity;
        // Per-axis scatter owns the main canvas's voxel geometry during smooth
        // yaw; the single canvas retains only shapes and overlays. The caster
        // must use the same position quantization as the active raster path.
        const bool skipSingleCanvasVoxels = entity == perAxisCanvasEntity_ &&
                                            perAxisCanvases_ != nullptr &&
                                            perAxisCanvases_->isAllocated();
        if (skipSingleCanvasVoxels) {
            IRRender::device()->copyBufferSubData(
                voxelEntityIdBuf_,
                0,
                perAxisCanvases_->voxelEntityIds_.second,
                0,
                static_cast<std::size_t>(liveVoxelCount) * sizeof(IREntity::EntityId)
            );
        }
        if (voxelFaceBaker_ != nullptr) {
            voxelPosBuf_->bindBase(BufferTarget::SHADER_STORAGE, kBufferIndex_SingleVoxelPositions);
            voxelColorBuf_->bindBase(BufferTarget::SHADER_STORAGE, kBufferIndex_SingleVoxelColors);
            voxelActiveMaskBuf_->bindBase(
                BufferTarget::SHADER_STORAGE,
                kBufferIndex_VoxelActiveMask
            );
            {
                IR_PROFILE_SCOPE("voxelSunFaces");
                IRRender::GpuSubStageScope gpuScope("voxelSunFaces");
                voxelFaceBaker_->bakeVoxelFaces(
                    effectiveVoxelCount,
                    *sunFaceChunkVisBuf_,
                    renderMode == 0 ? 1 : effectiveSub,
                    canvasLocalRotation,
                    triangleCanvasTextures.renderedCellOffset_,
                    skipSingleCanvasVoxels
                );
            }
            chunkVisBuf_->bindBase(BufferTarget::SHADER_STORAGE, kBufferIndex_ChunkVisibility);
            winnerPlaceholderBuf_->bindBase(
                BufferTarget::SHADER_STORAGE,
                kBufferIndex_PerAxisResolveScratch
            );
        }

        // Completed slots only, each with the metadata of the compact that
        // produced it; a direct read of the live params would wait for the
        // latest compact on GL and read unexecuted work on Metal.
        cullStatsRing_.drainCompleted(
            IRRender::device()->completedSubmissionSerial(),
            [this](int slot, const CullStatsProducer &producer) {
                readCullStats(*cullStatsBuffers_[slot], producer);
            }
        );

        const VoxelIndirectDispatchParams zeroed{};
        indirectBuf_->subData(0, sizeof(VoxelIndirectDispatchParams), &zeroed);
        // Struct 1 (the shadow-feeder dispatch) shares indirectBuf_
        // at kPerAxisSsboAlignBytes; its count slot must start zeroed before the
        // compact tail-appends feeders into it. Single-canvas mode only — the
        // per-axis split routes through PerAxisIndirectDispatchParams and never
        // reads this struct, so zeroing it there is a harmless no-op.
        indirectBuf_->subData(
            static_cast<std::ptrdiff_t>(kPerAxisSsboAlignBytes),
            sizeof(VoxelIndirectDispatchParams),
            &zeroed
        );

        // Per-axis store list-walk split. For exactly the main-canvas-
        // rotating compact (whose voxels the per-axis dispatch consumes, and
        // whose single-canvas pass is skipped above) route the compact's writes
        // into the three axis-keyed regions instead of the single full list:
        // bind the per-axis buffers onto 25/26 and pass the region stride through
        // the otherwise-dead perAxisRoute_ slot (non-zero = split mode; the store
        // shaders never see this value — single-canvas is skipped and the per-axis
        // pass re-uploads perAxisRoute_ to 1/2/3). Every other compact keeps the
        // single full list, byte-identical to master.
        const bool perAxisSplit = skipSingleCanvasVoxels;
        if (perAxisSplit) {
            constexpr int kPerAxisIndirectWords =
                3 * kPerAxisSsboAlignBytes / static_cast<int>(sizeof(std::uint32_t));
            const std::uint32_t zeroedPerAxisIndirect[kPerAxisIndirectWords] = {};
            perAxisIndirectBuf_->subData(0, sizeof(zeroedPerAxisIndirect), zeroedPerAxisIndirect);
            perAxisCompactedBuf_->bindBase(
                BufferTarget::SHADER_STORAGE,
                kBufferIndex_CompactedVoxelIndices
            );
            perAxisIndirectBuf_->bindBase(
                BufferTarget::SHADER_STORAGE,
                kBufferIndex_IndirectDispatchParams
            );
            frameData_.perAxisRoute_ = perAxisRegionStride_;
            frameDataBuf_->subData(0, sizeof(FrameDataVoxelToCanvas), &frameData_);
        }

        // The ceiling specialization runs only where the compact's grid cull
        // runs: the canvas's own fog window (the world-placed detached canvas
        // binds the placeholder here and stage 1 alone cuts that route).
        const bool compactCeiling =
            fog != nullptr && IRPrefab::Fog::anyCeilingEnabled(fog->observers_);
        (compactCeiling ? compactCeilingProgram_ : compactProgram_)->use();
        // Fog cull input: the real fog window texture for the world fog
        // canvas, else the shared 1×1 all-visible placeholder (compact shader
        // short-circuits on imageSize<=1 → no cull, byte-identical to master).
        // Bound right before the dispatch so an intervening chunk-occlusion
        // pre-pass can't leave a stale texture on image slot 0. The detached
        // cut-section path deliberately keeps the placeholder here (cutSectionFog
        // is only consumed by STAGE_1/STAGE_2, which apply the world-column offset
        // the compact's model-column cull cannot).
        (fog != nullptr ? fog->getTexture() : fogCullPlaceholder_)
            ->bindAsImage(0, TextureAccess::READ_ONLY, TextureFormat::RG32UI);
        // Analytic vision-circle cull input: upload the CURRENT frame's circles
        // (FOG_TO_TRIXEL runs later, so its copy would be a frame stale) and bind
        // at slot 27. A column a live circle covers is kept even when its grid
        // cell is unexplored, so a voxel-floor scene driven purely by
        // setVisionCircle keeps its floor. The world-placed detached canvas uploads
        // the MAIN canvas's circles here (via cutSectionFog) so STAGE_1/STAGE_2 see
        // a non-zero count; non-fog canvases keep the seeded count-0 buffer (the
        // shader short-circuits on the placeholder anyway).
        if (cutSectionFog != nullptr) {
            fogObserverBuf_->subData(0, sizeof(FrameDataFogObservers), &cutSectionFog->observers_);
        }
        fogObserverBuf_->bindBase(BufferTarget::UNIFORM, kBufferIndex_FogObservers);
        // Per-voxel occlusion cull Hi-Z input. Bind the finest Hi-Z level as a
        // read-only IMAGE at a unit distinct from the fog image at 0. The compact
        // reads it only when frameData_.occlusionCullMipCount_ > 0; a canvas with
        // no Hi-Z chain (<=1px) binds the R32I distance texture as a never-read
        // sentinel so the argument table stays satisfied.
        constexpr int kHiZLevel0CompactTextureUnit = 1;
        const Texture2D *hiZLevel0 = (triangleCanvasTextures.hiZMipCount() > 0)
                                         ? triangleCanvasTextures.getHiZMip(0)
                                         : triangleCanvasTextures.getTextureDistances();
        hiZLevel0->bindAsImage(
            kHiZLevel0CompactTextureUnit,
            TextureAccess::READ_ONLY,
            TextureFormat::R32I
        );
        constexpr int kCompactLocalSize = 64;
        // Inverse-resample walks the D dest slots; the source path walks the live
        // source count. frameData_.voxelCount_ (the compact's per-slot guard) was
        // set to the same effectiveVoxelCount above.
        const int compactGroups = IRMath::divCeil(effectiveVoxelCount, kCompactLocalSize);
        const ivec2 compactGrid = voxelDispatchGridForCount(compactGroups);
        {
            IRRender::GpuSubStageScope gpuScope("voxelCompact");
            IR_PROFILE_SCOPE("vs1_compact");
            IRRender::device()->dispatchCompute(compactGrid.x, compactGrid.y, 1);
            IRRender::device()->memoryBarrier(BarrierType::SHADER_STORAGE);
            IRRender::publishIndirectArgs(
                perAxisSplit ? perAxisIndirectBuf_ : indirectBuf_,
                0,
                perAxisSplit ? perAxisIndirectArgsBuf_ : indirectArgsBuf_,
                0,
                static_cast<std::size_t>(perAxisSplit ? 3 : 2) * kPerAxisSsboAlignBytes
            );
        }

        const bool countWinners = countVoxelWinners_ && gpuStageTiming().enabled_ && !rotating &&
                                  !canvasLocalRotation.isDetached() && revoxBuffer == nullptr;
        int cullStatsSlot = -1;
        if (gpuStageTiming().enabled_) {
            const int slot = cullStatsRing_.write(
                IRRender::device()->submissionSerial(),
                {perAxisSplit,
                 static_cast<std::uint32_t>(effectiveVoxelCount),
                 sunFaceAdmittedCount,
                 countWinners}
            );
            cullStatsSlot = slot;
            if (slot == static_cast<int>(cullStatsBuffers_.size())) {
                cullStatsBuffers_.push_back(
                    IRRender::createResource<Buffer>(
                        nullptr,
                        static_cast<std::size_t>(3) * kPerAxisSsboAlignBytes,
                        BUFFER_STORAGE_DYNAMIC
                    )
                        .second
                );
            }
            IRRender::device()->copyBufferSubData(
                perAxisSplit ? perAxisIndirectBuf_ : indirectBuf_,
                0,
                cullStatsBuffers_[slot],
                0,
                static_cast<std::size_t>(perAxisSplit ? 3 : 2) * kPerAxisSsboAlignBytes
            );
        }

        if (perAxisSplit) {
            // Reset perAxisRoute_ for any downstream UBO read; the per-axis pass
            // sets it to 1/2/3 itself. 25/26 stay bound to the per-axis buffers —
            // dispatchPerAxisCanvases consumes them via bindRange and restores
            // 25/26 to the full compact buffers when it finishes.
            frameData_.perAxisRoute_ = 0;
            frameDataBuf_->subData(0, sizeof(FrameDataVoxelToCanvas), &frameData_);
        }

        if (!skipSingleCanvasVoxels) {
            stage1Program_->use();
            // Per-voxel analytic fog clip + cut faces:
            // re-bind the fog grid (slot 0) + live vision circles (binding 27) for
            // STAGE_1. The compact bound these above and GL state persists across
            // the program switch, but Metal's per-encoder argument table needs them
            // set on this dispatch too. Real fog on the world fog canvas OR the main
            // canvas's world fog for a world-placed detached re-voxelize canvas
            // (cutSectionFog), else the 1×1 all-visible placeholder (the clip
            // no-ops, byte-identical).
            (cutSectionFog != nullptr ? cutSectionFog->getTexture() : fogCullPlaceholder_)
                ->bindAsImage(0, TextureAccess::READ_ONLY, TextureFormat::RG32UI);
            fogObserverBuf_->bindBase(BufferTarget::UNIFORM, kBufferIndex_FogObservers);
            triangleCanvasTextures.getTextureDistances()
                ->bindAsImage(1, TextureAccess::READ_ONLY, TextureFormat::R32I);
            {
                IRRender::GpuSubStageScope gpuScope("voxelStage1");
                IR_PROFILE_SCOPE("vs1_stage1");
                IRRender::device()->dispatchComputeIndirect(indirectArgsBuf_, 0);
                // Second, shadow-feeder dispatch (struct 1) — the
                // off-screen casters the compact tail-appended, rastered at the
                // strided feederSubCap² micro-grid instead of the visible effSub².
                // Bind the feeder-pass program (the IR_FEEDER_PASS 1 compile-time
                // specialization of the shared stage-1 body; the
                // visible program carries none of the feeder branches, so no
                // runtime predication tax) and bindRange binding 26 onto struct 1
                // so the feeder kernel reads its count/numGroupsX — and
                // dispatchComputeIndirect reads its grid — from that struct. Empty
                // (every workgroup early-returns) when the compact classified zero
                // feeders (shadows off / all on-screen). Every image/SSBO/UBO bind
                // from the visible dispatch persists: nothing runs between the two
                // stage-1 dispatches, and ->use() switches only the pipeline, not
                // the tracked resource table (Metal re-binds the whole table per
                // dispatch, GL state persists), so ONLY the program + the binding-26
                // range change. The feeder program is registered in
                // metal_pipeline.cpp's functionUsesImageAtomicScratch +
                // threadgroupSizeForFunctionName lists, so its atomic distance
                // writes land in the same scratch with the same lane layout. One
                // image barrier covers both stage-1 dispatches before stage 2 reads
                // the distances.
                stage1FeederProgram_->use();
                indirectBuf_->bindRange(
                    BufferTarget::SHADER_STORAGE,
                    kBufferIndex_IndirectDispatchParams,
                    static_cast<std::ptrdiff_t>(kPerAxisSsboAlignBytes),
                    sizeof(VoxelIndirectDispatchParams)
                );
                IRRender::device()->dispatchComputeIndirect(
                    indirectArgsBuf_,
                    static_cast<std::ptrdiff_t>(kPerAxisSsboAlignBytes)
                );
                // Restore struct 0 on binding 26 so stage 2's
                // dispatchComputeIndirect(indirectBuf_, 0) and the next canvas
                // read it. Stage 2 rebinds its own program, so stage1Program_
                // needn't be restored here.
                indirectBuf_->bindBase(
                    BufferTarget::SHADER_STORAGE,
                    kBufferIndex_IndirectDispatchParams
                );
                IRRender::device()->memoryBarrier(BarrierType::SHADER_IMAGE_ACCESS);
                // on Metal both stage-1 dispatches atomic-min their depth
                // into the texture's sibling scratch BUFFER, and the only pass
                // that writes the distance TEXTURE — stage 2's winner tap — skips
                // feeders (the depth-only skip). So ring texels stay at the
                // 65535 clear sentinel in the texture, and every texture-reading
                // consumer (BAKE_SUN_SHADOW_MAP, COMPUTE_VOXEL_AO) loses the
                // feeder ring that GL's imageAtomicMin writes straight to the
                // texture. Materialize the scratch here to restore that parity.
                // No-op on GL (defaulted virtual).
                //
                // Whole-canvas, not ring-only rects: at this point the scratch IS
                // the distance state GL's texture holds, so visible-domain texels
                // resolve to the identical values stage 2 is about to re-store
                // (its winner test IS scratch equality), untouched texels resolve
                // sentinel onto sentinel (clearTexImage mirrors the clear into the
                // scratch), and only the texels GL has and Metal lacks change.
                // Stage 2 is order-independent of this blit — it re-tests depth
                // from the scratch, never from the texture.
                if (shadowFeederRing && !occlusionCullActive) {
                    IRRender::device()->resolveImageAtomicScratch(
                        triangleCanvasTextures.getTextureDistances()
                    );
                }
            }

            if (occlusionCullActive) {
                IR_PROFILE_SCOPE("vs1_occlusion");
                IRRender::GpuSubStageScope gpuScope("voxelCardinalOcclusion");
                // Metal atomics live in scratch until explicitly resolved. The
                // cull must read the complete depth pass of this very frame.
                IRRender::device()->resolveImageAtomicScratch(
                    triangleCanvasTextures.getTextureDistances()
                );
                IRPrefab::OcclusionCull::detail::buildDistanceHiZ(
                    triangleCanvasTextures,
                    *currentHiZProgram_
                );
                IRRender::device()->memoryBarrier(BarrierType::TEXTURE_FETCH);
                if (frameData_.voxelRenderOptions_.x == 0) {
                    dispatchChunkOcclusion(voxelPool, triangleCanvasTextures, visibleVp);
                }
                frameData_.occlusionCullMipCount_ =
                    IRRender::getVoxelPerVoxelOcclusionEnabled() ? occlusionMipCount : 0;
                frameDataBuf_->subData(0, sizeof(FrameDataVoxelToCanvas), &frameData_);
                IRRender::device()->fillBuffer(indirectBuf_, 2 * kPerAxisSsboAlignBytes, 0);
                indirectBuf_->bindBase(
                    BufferTarget::SHADER_STORAGE,
                    kBufferIndex_IndirectDispatchParams
                );
                compactedBuf_->bindBase(
                    BufferTarget::SHADER_STORAGE,
                    kBufferIndex_CompactedVoxelIndices
                );
                (compactCeiling ? compactCeilingProgram_ : compactProgram_)->use();
                (fog != nullptr ? fog->getTexture() : fogCullPlaceholder_)
                    ->bindAsImage(0, TextureAccess::READ_ONLY, TextureFormat::RG32UI);
                hiZLevel0->bindAsImage(1, TextureAccess::READ_ONLY, TextureFormat::R32I);
                IRRender::device()->dispatchCompute(compactGrid.x, compactGrid.y, 1);
                IRRender::device()->memoryBarrier(BarrierType::SHADER_STORAGE);
                IRRender::publishIndirectArgs(
                    indirectBuf_,
                    0,
                    indirectArgsBuf_,
                    0,
                    2 * kPerAxisSsboAlignBytes
                );
                if (cullStatsSlot >= 0) {
                    IRRender::device()->copyBufferSubData(
                        indirectBuf_,
                        0,
                        cullStatsBuffers_[cullStatsSlot],
                        0,
                        2 * kPerAxisSsboAlignBytes
                    );
                }
                triangleCanvasTextures.getTextureDistances()
                    ->bindAsImage(1, TextureAccess::READ_ONLY, TextureFormat::R32I);
            }

            // Projected source faces and displaced cells can quantize to equal
            // depth keys. Elect one pool index before any non-atomic color write.
            const bool cardinalElection =
                !sourceFaceDisplay &&
                (countWinners || voxelPool.storeTiesPossible_ ||
                 (canvasLocalRotation.isDetached() && !canvasLocalRotation.reVoxelize_));
            if (cardinalElection) {
                ensureCardinalWinnerCapacity(triangleCanvasTextures.size_);
                // Reset this canvas's cell span to the 0xFFFFFFFF no-winner
                // sentinel (repeating byte → GPU-side fill on both backends).
                IRRender::device()->fillBuffer(
                    cardinalWinner_.second,
                    static_cast<std::size_t>(triangleCanvasTextures.size_.x) *
                        static_cast<std::size_t>(triangleCanvasTextures.size_.y) *
                        sizeof(std::uint32_t),
                    0xFFu
                );
                cardinalWinner_.second->bindBase(
                    BufferTarget::SHADER_STORAGE,
                    kBufferIndex_PerAxisResolveScratch
                );
                stage1WinnerResolveProgram_->use();
                // Same argument set as the visible stage-1 dispatch — re-bind
                // the per-dispatch pieces for Metal's per-encoder argument
                // table (GL state persists across the program switch).
                (cutSectionFog != nullptr ? cutSectionFog->getTexture() : fogCullPlaceholder_)
                    ->bindAsImage(0, TextureAccess::READ_ONLY, TextureFormat::RG32UI);
                fogObserverBuf_->bindBase(BufferTarget::UNIFORM, kBufferIndex_FogObservers);
                triangleCanvasTextures.getTextureDistances()
                    ->bindAsImage(1, TextureAccess::READ_ONLY, TextureFormat::R32I);
                // Struct 0 ONLY — deliberate symmetry: stage 2 itself
                // dispatches only struct 0, and no on-screen pixel resolves
                // from a feeder at the shipped kGpuMargin, so there is no
                // feeder election dispatch. That is a MEASURED property of the
                // margin vs the cardinal NONE-path emit hull, not a proof —
                // see the stage-2 skip's own comment
                // (c_voxel_to_trixel_stage_2_body.glsl) for the derivation and
                // scripts/feeder-margin-verify.py for the gate that holds it.
                {
                    IRRender::GpuSubStageScope gpuScope("voxelCardinalElect");
                    IR_PROFILE_SCOPE("vs1_elect");
                    IRRender::device()->dispatchComputeIndirect(indirectArgsBuf_, 0);
                    // The winner SSBO writes must land before stage 2's guard reads.
                    IRRender::device()->memoryBarrier(BarrierType::SHADER_STORAGE);
                }
            }

            if (countWinners && cullStatsSlot >= 0) {
                const std::size_t seenBytes =
                    static_cast<std::size_t>(IRMath::divCeil(effectiveVoxelCount, 32)) *
                    sizeof(std::uint32_t);
                IRRender::device()->fillBuffer(winnerSeenBuf_, seenBytes, 0);
                winnerSeenBuf_->bindBase(
                    BufferTarget::SHADER_STORAGE,
                    kBufferIndex_VoxelWinnerSeen
                );
                winnerCountProgram_->use();
                triangleCanvasTextures.getTextureDistances()
                    ->bindAsImage(1, TextureAccess::READ_ONLY, TextureFormat::R32I);
                constexpr int kWinnerCountGroupSize = 16;
                IRRender::device()->dispatchCompute(
                    IRMath::divCeil(triangleCanvasTextures.size_.x, kWinnerCountGroupSize),
                    IRMath::divCeil(triangleCanvasTextures.size_.y, kWinnerCountGroupSize),
                    1
                );
                IRRender::device()->memoryBarrier(BarrierType::BUFFER_UPDATE);
                constexpr auto countOffset =
                    offsetof(VoxelIndirectDispatchParams, winningVoxelCount);
                IRRender::device()->copyBufferSubData(
                    indirectBuf_,
                    countOffset,
                    cullStatsBuffers_[cullStatsSlot],
                    countOffset,
                    sizeof(std::uint32_t)
                );
                chunkVisBuf_->bindBase(BufferTarget::SHADER_STORAGE, kBufferIndex_ChunkVisibility);
            }

            // Stage 2 runs in the SAME per-canvas tick rather than as a separate
            // system. The compact + position/color SSBOs (`voxelPosBuf_`,
            // `voxelColorBuf_`, `CompactedVoxelIndices`, `IndirectDispatchParams`)
            // are single-instance, shared across every voxel-pool canvas. A
            // separate STAGE_2 system runs after STAGE_1 has ticked *all*
            // canvases, so those buffers only ever hold the last canvas's data —
            // every detached canvas would rasterize the wrong voxels. Folding the
            // stage-2 dispatch in here keeps each canvas's upload→compact→stage1
            // →stage2 sequence atomic before the next canvas overwrites the
            // buffers.
            // a flagged pool runs the winner-guarded stage-2 variant in
            // place of the default — same UBO, same dispatch, same taps, plus
            // the per-cell winner guard resolved by the election above.
            if (sourceFaceDisplay) {
                triangleCanvasTextures.sourceFaces_.second->bindBase(
                    BufferTarget::SHADER_STORAGE,
                    kBufferIndex_SourceVoxelFaces
                );
                triangleCanvasTextures.sourceFaceOrder_.second->bindBase(
                    BufferTarget::SHADER_STORAGE,
                    kBufferIndex_PerAxisResolveScratch
                );
            }
            (cardinalElection ? stage2WinnerProgram_ : stage2Program_)->use();
            triangleCanvasTextures.getTextureColorsForGeometryWrite()
                ->bindAsImage(0, TextureAccess::WRITE_ONLY, TextureFormat::RGBA8);
            // Stage 2 sets the cardinal-voxel bit on every tap under exactly the
            // shader's uniform gate (single-canvas route, not detached, zero
            // residual yaw). Without a cut-section fog no tap carries the cut-face
            // bit, so every texel this canvas's voxels cover is a cardinal voxel
            // surface. Stage 1's depth taps land on the same texels, apart from
            // off-screen shadow feeders that no presented pixel reads.
            const bool cardinalVoxelSurfaces =
                frameData_.perAxisRoute_ == 0 && frameData_.isDetachedCanvas_ <= 0.5f &&
                frameData_.residualYaw_ == 0.0f && cutSectionFog == nullptr && !sourceFaceDisplay;
            triangleCanvasTextures.bindDistancesForWrite(
                1,
                TextureAccess::WRITE_ONLY,
                cardinalVoxelSurfaces ? CanvasDistanceContent::CARDINAL_VOXEL_SURFACE
                                      : CanvasDistanceContent::QUERIED
            );
            triangleCanvasTextures.getTextureEntityIds()
                ->bindAsImage(2, TextureAccess::WRITE_ONLY, TextureFormat::RG32UI);
            // Fog cut-face inputs: STAGE_2 re-evaluates STAGE_1's
            // cut-face predicate so its colour tap lands on the same faces, so it
            // needs the fog grid + observers too. Slot 0 holds the colour output
            // here, so the fog grid binds on slot 3 (slots 1/2 = distance +
            // entity-id outputs). Real fog on the world fog canvas OR the main
            // canvas's world fog for a world-placed detached re-voxelize canvas
            // (cutSectionFog), else the 1×1 placeholder (the cut-face test no-ops,
            // byte-identical). Metal needs both bound on this dispatch since the
            // kernel declares them.
            (cutSectionFog != nullptr ? cutSectionFog->getTexture() : fogCullPlaceholder_)
                ->bindAsImage(3, TextureAccess::READ_ONLY, TextureFormat::RG32UI);
            fogObserverBuf_->bindBase(BufferTarget::UNIFORM, kBufferIndex_FogObservers);
            {
                IRRender::GpuSubStageScope gpuScope("voxelStage2");
                IR_PROFILE_SCOPE("vs1_stage2");
                IRRender::device()->dispatchComputeIndirect(indirectArgsBuf_, 0);
                IRRender::device()->memoryBarrier(BarrierType::SHADER_IMAGE_ACCESS);
            }
            if (sourceFaceDisplay) {
                // Source emission does not write texture depths; AO still needs the settled raster.
                IRRender::device()->resolveImageAtomicScratch(
                    triangleCanvasTextures.getTextureDistances()
                );
                sortFaceRecords(
                    triangleCanvasTextures.sourceFaceOrder_.second,
                    ivec4(0, 0, 128, triangleCanvasTextures.sourceFaceOrderCapacity_),
                    triangleCanvasTextures.sourceFaceOrderCapacity_
                );
                IRRender::device()->memoryBarrier(BarrierType::SHADER_STORAGE);
                IRRender::device()->memoryBarrier(BarrierType::COMMAND);
                winnerPlaceholderBuf_->bindBase(
                    BufferTarget::SHADER_STORAGE,
                    kBufferIndex_PerAxisResolveScratch
                );
                voxelActiveMaskBuf_->bindBase(
                    BufferTarget::SHADER_STORAGE,
                    kBufferIndex_VoxelActiveMask
                );
            }
            if (cardinalElection) {
                // Restore the never-unbound placeholder on 28 so the next
                // canvas's default dispatches retain the required binding
                // state; every
                // real consumer of 28 (per-axis, sun bake, light grid) re-binds
                // itself regardless.
                winnerPlaceholderBuf_->bindBase(
                    BufferTarget::SHADER_STORAGE,
                    kBufferIndex_PerAxisResolveScratch
                );
            }
        }

        // Smooth camera Z-yaw: once the single-canvas pass above
        // has run (and left the compacted-voxel list + indirect params intact),
        // route the visible faces into the three per-axis canvases. Only the
        // main world canvas owns them, and only while rotating. At a cardinal
        // they are released, so this is skipped and the frame retains the
        // single-canvas output.
        if (entity == perAxisCanvasEntity_ && perAxisCanvases_ != nullptr &&
            perAxisCanvases_->isAllocated()) {
            dispatchPerAxisCanvases(
                *perAxisCanvases_,
                fog,
                voxelPool.storeTiesPossible_,
                admittedChunkCount,
                static_cast<std::uint32_t>(effectiveVoxelCount)
            );
        }
    }

    void endTick() {
        renderRunWitness().recordVoxelUploads(frameRecordUploadBytes_, frameMaskUploadBytes_);
    }

    void beginTick() {
        frameRecordUploadBytes_ = 0;
        frameMaskUploadBytes_ = 0;
        ++uploadAuditFrame_;
        cullViewport_ = &IRRender::cullViewportSingleton();
        IRPrefab::CanvasCoverage::syncMainBacking();
        renderRunWitness().openPoolFrame();
        renderRunWitness().recordPose(
            IRPrefab::Camera::getYaw(),
            IRRender::getCameraZoom().x,
            IRRender::hasRotationPivotFocus()
        );
        voxelFaceBaker_ = nullptr;
        const auto bakeSystem = findSystem(BAKE_SUN_SHADOW_MAP);
        if (bakeSystem != kNullSystemId) {
            auto *baker = getSystemParams<System<BAKE_SUN_SHADOW_MAP>>(bakeSystem);
            if (baker->beginVoxelFaceCoverage()) {
                voxelFaceBaker_ = baker;
                winnerPlaceholderBuf_->bindBase(
                    BufferTarget::SHADER_STORAGE,
                    kBufferIndex_PerAxisResolveScratch
                );
            }
        }
        // Resolve sun direction once per frame so the per-entity tick
        // reads the cached value instead of scanning C_LightSource
        // once per voxel-pool-canvas pair.
        shadowFeederParams_ =
            IRPrefab::SunShadow::voxelRasterFeederParams(voxelFaceBaker_ != nullptr);
        sunFaceFeederParams_ = voxelFaceBaker_ != nullptr
                                   ? IRPrefab::SunShadow::frameShadowFeederParams()
                                   : shadowFeederParams_;
        // Re-accumulated across this frame's canvases by the per-canvas tick.
        frameShadowFeederRingNonEmpty_ = false;

        IREntity::EntityId backgroundCanvas = IRRender::getCanvas("background");
        auto background =
            IREntity::getComponentOptional<C_TriangleCanvasBackground>(backgroundCanvas);
        auto backgroundTextures =
            IREntity::getComponentOptional<C_TriangleCanvasTextures>(backgroundCanvas);
        if (background.has_value() && backgroundTextures.has_value()) {
            (*background.value()).clearCanvasWithBackground(*backgroundTextures.value());
        }

        // Allocate / release the main canvas's per-axis trixel canvases for
        // smooth camera Z-yaw. Idempotent and once-per-frame; only
        // transitions on rotation start/stop; it only manages storage.
        IRPrefab::PerAxisCanvas::syncAllocationToCameraYaw();

        // Same lazy lifecycle for DETACHED_REVOXELIZE pools' resident GPU locals
        // allocate + seed each pool's rigid locals once, and report the
        // live {canvas, &buffer} set the per-entity tick dispatches against (in
        // place of the CPU position flush). No-op for a scene with no re-voxelize
        // canvas — the list comes back empty.
        IRPrefab::DetachedRevoxelize::syncResidentBuffers(&detachedRevoxelizeBuffers_);

        // Resolve the main canvas's per-axis trixel canvases once per frame for
        // the per-entity tick to consume without a getComponent on its own
        // iterating canvas. Re-resolved every frame; never held across
        // frames. Null unless the main canvas has the component AND it is
        // currently allocated (camera rotating).
        perAxisCanvasEntity_ = IRRender::getCanvas("main");
        perAxisCanvases_ = nullptr;
        if (perAxisCanvasEntity_ != IREntity::kNullEntity) {
            auto perAxis =
                IREntity::getComponentOptional<C_PerAxisTrixelCanvases>(perAxisCanvasEntity_);
            if (perAxis.has_value()) {
                perAxisCanvases_ = perAxis.value();
            }
        }
        resolveOverflowRejection();

        // Resolve the MAIN canvas's fog once per frame for a world-placed detached
        // re-voxelize canvas to cross-section against. Gather it each frame
        // HERE so the world fog grid is fresh regardless of canvas tick order — a
        // detached canvas may tick before the main canvas, whose own
        // gatherFogWindow then finds nothing pending. Null on a scene with
        // no fog → the detached path falls back to the no-fog placeholder.
        worldFog_ = nullptr;
        if (perAxisCanvasEntity_ != IREntity::kNullEntity) {
            auto worldFogOpt =
                IREntity::getComponentOptional<C_CanvasFogOfWar>(perAxisCanvasEntity_);
            auto worldTextures =
                IREntity::getComponentOptional<C_TriangleCanvasTextures>(perAxisCanvasEntity_);
            if (worldFogOpt.has_value() && worldTextures.has_value()) {
                worldFog_ = worldFogOpt.value();
                gatherFogWindow(*worldFog_, IRMath::ivec2(IRRender::getMainCanvasSizeTrixels()));
            }
        }
    }

    static SystemId create() {
        IRRender::ensureCullViewportSingleton();
        IRRender::createNamedResource<ShaderProgram>(
            "VoxelCompactProgram",
            std::vector{ShaderStage{IRRender::kFileCompVoxelVisibilityCompact, ShaderType::COMPUTE}}
        );
        // Fog-ceiling compile-time specialization of the compact, built from the
        // shared body with IR_FOG_CEILING_PASS 1. Dispatched only for a canvas
        // whose bound fog window has a ceiling-enabled source live, so
        // VoxelCompactProgram stays byte-for-byte master's kernel.
        IRRender::createNamedResource<ShaderProgram>(
            "VoxelCompactCeilingProgram",
            std::vector{
                ShaderStage{IRRender::kFileCompVoxelVisibilityCompactCeiling, ShaderType::COMPUTE}
            }
        );
        IRRender::createNamedResource<ShaderProgram>(
            "SingleVoxelProgram1",
            std::vector{ShaderStage{IRRender::kFileCompVoxelToTrixelStage1, ShaderType::COMPUTE}}
        );
        // Feeder-pass compile-time specialization of stage 1, built from the
        // shared body with IR_FEEDER_PASS 1. Dispatched as the second stage-1 dispatch (struct 1)
        // so the visible SingleVoxelProgram1 stays byte-for-byte master's kernel.
        IRRender::createNamedResource<ShaderProgram>(
            "SingleVoxelProgram1Feeder",
            std::vector{
                ShaderStage{IRRender::kFileCompVoxelToTrixelStage1Feeder, ShaderType::COMPUTE}
            }
        );
        IRRender::createNamedResource<ShaderProgram>(
            "SingleVoxel2",
            std::vector{ShaderStage{IRRender::kFileCompVoxelToTrixelStage2, ShaderType::COMPUTE}}
        );
        // cardinal winner election: the IR_STORE_WINNER_ELECTION 1
        // specializations of the shared stage-1/stage-2 bodies, dispatched only
        // for pools whose storeTiesPossible_ flag is set — the default
        // SingleVoxelProgram1 / SingleVoxel2 stay byte-for-byte master's
        // kernels (the election code is textually absent from their compiles).
        IRRender::createNamedResource<ShaderProgram>(
            "SingleVoxelWinnerResolve",
            std::vector{ShaderStage{
                IRRender::kFileCompVoxelToTrixelStage1WinnerResolve,
                ShaderType::COMPUTE
            }}
        );
        IRRender::createNamedResource<ShaderProgram>(
            "SingleVoxel2Winner",
            std::vector{
                ShaderStage{IRRender::kFileCompVoxelToTrixelStage2Winner, ShaderType::COMPUTE}
            }
        );
        // Chunk-occlusion HZB pre-pass program.
        IRRender::createNamedResource<ShaderProgram>(
            "ChunkOcclusionProgram",
            std::vector{ShaderStage{IRRender::kFileCompChunkOcclusionCull, ShaderType::COMPUTE}}
        );
        IRRender::createNamedResource<ShaderProgram>(
            "VoxelCurrentHiZProgram",
            std::vector{ShaderStage{IRRender::kFileCompBuildDistanceHiZ, ShaderType::COMPUTE}}
        );
        IRRender::createNamedResource<ShaderProgram>(
            "VoxelWinnerCountProgram",
            std::vector{ShaderStage{IRRender::kFileCompVoxelWinnerCount, ShaderType::COMPUTE}}
        );
        // Per-axis empty-cell compaction pre-pass — run in this
        // system right after the per-axis stores, feeding the per-axis compute
        // stages + the framebuffer scatter (see compactPerAxisCells).
        IRRender::createNamedResource<ShaderProgram>(
            "PerAxisCellCompactProgram",
            std::vector{ShaderStage{IRRender::kFileCompPerAxisCellCompact, ShaderType::COMPUTE}}
        );
        IRRender::createNamedResource<ShaderProgram>(
            "PerAxisCellFinalizeProgram",
            std::vector{ShaderStage{IRRender::kFileCompPerAxisCellFinalize, ShaderType::COMPUTE}}
        );
        IRRender::createNamedResource<ShaderProgram>(
            "PerAxisCellClearProgram",
            std::vector{ShaderStage{IRRender::kFileCompPerAxisCellClear, ShaderType::COMPUTE}}
        );
        // The per-axis list walks: IR_PER_AXIS_PASS 1 specializations of the
        // shared stage bodies, one invocation per list entry, so the general
        // stage-1/2 kernels carry no per-axis code. The append also defines
        // IR_OVERFLOW_APPEND 1, so the store kernel carries neither the append
        // nor its occluder test.
        IRRender::createNamedResource<ShaderProgram>(
            "SingleVoxelPerAxisStore",
            std::vector{
                ShaderStage{IRRender::kFileCompVoxelToTrixelStage1PerAxis, ShaderType::COMPUTE}
            }
        );
        IRRender::createNamedResource<ShaderProgram>(
            "SingleVoxelPerAxisWinnerResolve",
            std::vector{ShaderStage{
                IRRender::kFileCompVoxelToTrixelStage1PerAxisWinnerResolve,
                ShaderType::COMPUTE
            }}
        );
        IRRender::createNamedResource<ShaderProgram>(
            "SingleVoxel2PerAxis",
            std::vector{
                ShaderStage{IRRender::kFileCompVoxelToTrixelStage2PerAxis, ShaderType::COMPUTE}
            }
        );
        IRRender::createNamedResource<ShaderProgram>(
            "SingleVoxelOverflowAppend",
            std::vector{ShaderStage{
                IRRender::kFileCompVoxelToTrixelStage1OverflowAppend,
                ShaderType::COMPUTE
            }}
        );
        IRRender::createNamedResource<ShaderProgram>(
            "PerAxisOccluderReduceProgram",
            std::vector{ShaderStage{IRRender::kFileCompPerAxisOccluderReduce, ShaderType::COMPUTE}}
        );
        // overflow-entry canonical sort — dispatched after the mode-3
        // append so the overflow draw's entry order is a pure function of the
        // appended set (see the kernel header for the pass structure).
        IRRender::createNamedResource<ShaderProgram>(
            "PerAxisOverflowSortProgram",
            std::vector{ShaderStage{IRRender::kFileCompPerAxisOverflowSort, ShaderType::COMPUTE}}
        );
        // Detached re-voxelize GPU scatter compute and its per-frame params UBO.
        // The resident locals SSBO is owned per-canvas by
        // C_DetachedRevoxelizeBuffer (allocated lazily), so only the program and
        // the single-instance params buffer live here.
        IRRender::createNamedResource<ShaderProgram>(
            "RevoxelizeDetachedProgram",
            std::vector{ShaderStage{IRRender::kFileCompRevoxelizeDetached, ShaderType::COMPUTE}}
        );
        IRRender::createNamedResource<Buffer>(
            "RevoxelizeDetachedParamsBuffer",
            nullptr,
            sizeof(RevoxelizeDetachedParams),
            BUFFER_STORAGE_DYNAMIC,
            BufferTarget::UNIFORM,
            kBufferIndex_RevoxelizeDetachedParams
        );
        IRRender::createNamedResource<Buffer>(
            "SingleVoxelFrameData",
            nullptr,
            sizeof(FrameDataVoxelToCanvas),
            BUFFER_STORAGE_DYNAMIC,
            BufferTarget::UNIFORM,
            kBufferIndex_FrameDataVoxelToCanvas
        );
        // the stage-1/2 kernels declare the per-axis winner scratch at
        // kBufferIndex_PerAxisResolveScratch (28). The real scratch is
        // allocated lazily with the per-axis canvases; this placeholder
        // guarantees index 28 is never unbound for the single-canvas /
        // detached dispatches, which gate every access behind their compiled
        // variant but can run before any lighting system
        // has bound 28 (Metal re-binds the shadow table per encoder).
        IRRender::createNamedResource<Buffer>(
            "PerAxisWinnerPlaceholder",
            nullptr,
            sizeof(std::uint32_t),
            BUFFER_STORAGE_DYNAMIC,
            BufferTarget::SHADER_STORAGE,
            kBufferIndex_PerAxisResolveScratch
        );
        IRRender::createNamedResource<Buffer>(
            "OverflowSortArgs",
            nullptr,
            detail::kOverflowSortArgsBytes,
            BUFFER_STORAGE_DYNAMIC
        );
        IRRender::createNamedResource<Buffer>(
            "OverflowSortArgsCopy",
            nullptr,
            detail::kOverflowSortArgsBytes,
            BUFFER_STORAGE_NONE
        );
        const int maxSingleVoxels = IRRender::VoxelPoolConfig::getTotalSize();
        IRRender::createNamedResource<Buffer>(
            "VoxelPositionBuffer",
            nullptr,
            maxSingleVoxels * sizeof(IRRender::VoxelGpuPosition),
            BUFFER_STORAGE_DYNAMIC,
            BufferTarget::SHADER_STORAGE,
            kBufferIndex_SingleVoxelPositions
        );
        IRRender::createNamedResource<Buffer>(
            "VoxelColorBuffer",
            nullptr,
            maxSingleVoxels * sizeof(C_Voxel),
            BUFFER_STORAGE_DYNAMIC,
            BufferTarget::SHADER_STORAGE,
            kBufferIndex_SingleVoxelColors
        );
        const int maxActiveMaskWords =
            IRMath::divCeil(maxSingleVoxels, static_cast<int>(kVoxelActiveMaskBits));
        IRRender::createNamedResource<Buffer>(
            "VoxelActiveMaskBuffer",
            nullptr,
            maxActiveMaskWords * sizeof(std::uint32_t),
            BUFFER_STORAGE_DYNAMIC,
            BufferTarget::SHADER_STORAGE,
            kBufferIndex_VoxelActiveMask
        );
        IRRender::createNamedResource<Buffer>(
            "VoxelEntityIdBuffer",
            nullptr,
            maxSingleVoxels * sizeof(IREntity::EntityId),
            BUFFER_STORAGE_DYNAMIC,
            BufferTarget::SHADER_STORAGE,
            kBufferIndex_VoxelEntityIds
        );
        const int maxVoxelPoolChunks = IRMath::divCeil(maxSingleVoxels, IRRender::kVoxelChunkSize);
        IRRender::createNamedResource<Buffer>(
            "VoxelWinnerSeen",
            nullptr,
            static_cast<std::size_t>(IRMath::divCeil(maxSingleVoxels, 32)) * sizeof(std::uint32_t),
            BUFFER_STORAGE_DYNAMIC
        );
        IRRender::createNamedResource<Buffer>(
            "ChunkVisibilityBuffer",
            nullptr,
            maxVoxelPoolChunks * sizeof(std::uint32_t),
            BUFFER_STORAGE_DYNAMIC,
            BufferTarget::SHADER_STORAGE,
            kBufferIndex_ChunkVisibility
        );
        IRRender::createNamedResource<Buffer>(
            "SunFaceChunkVisibilityBuffer",
            nullptr,
            maxVoxelPoolChunks * sizeof(std::uint32_t),
            BUFFER_STORAGE_DYNAMIC
        );
        IRRender::createNamedResource<Buffer>(
            "CompactedVoxelIndices",
            nullptr,
            maxSingleVoxels * sizeof(std::uint32_t),
            BUFFER_STORAGE_DYNAMIC,
            BufferTarget::SHADER_STORAGE,
            kBufferIndex_CompactedVoxelIndices
        );
        // Two 256 B-aligned structs: struct 0 = the visible dispatch, struct 1
        // (offset kPerAxisSsboAlignBytes) = the shadow-feeder
        // dispatch. The compact writes struct 1's count/dims and the CPU
        // bindRanges it onto binding 26 for the second stage-1 dispatch, so the
        // buffer must reach that slot (single-canvas mode only; the per-axis
        // split routes through PerAxisIndirectDispatchParams instead).
        IRRender::createNamedResource<Buffer>(
            "IndirectDispatchParams",
            nullptr,
            static_cast<size_t>(2) * kPerAxisSsboAlignBytes,
            BUFFER_STORAGE_DYNAMIC,
            BufferTarget::SHADER_STORAGE,
            kBufferIndex_IndirectDispatchParams
        );
        IRRender::createNamedResource<Buffer>(
            "IndirectDispatchArgs",
            nullptr,
            static_cast<size_t>(2) * kPerAxisSsboAlignBytes,
            BUFFER_STORAGE_NONE
        );
        IRRender::createNamedResource<Buffer>(
            "PerAxisIndirectDispatchArgs",
            nullptr,
            static_cast<size_t>(3) * kPerAxisSsboAlignBytes,
            BUFFER_STORAGE_NONE
        );

        // Per-axis store list-walk split. One list buffer holding three
        // axis-keyed regions + one indirect-params buffer holding three dispatch
        // structs. Sized so each region's / struct's byte offset is a multiple of
        // kPerAxisSsboAlignBytes (the portable-safe SSBO bind-range alignment) —
        // these are bound onto 25/26 via bindRange at per-axis dispatch time.
        // Created with the same 25/26 bind indices but restored to the full
        // compact buffers below, so the steady-state binding (single-canvas +
        // every other canvas's compact) is unchanged.
        constexpr int kPerAxisStrideAlignElems =
            kPerAxisSsboAlignBytes / static_cast<int>(sizeof(std::uint32_t));
        const int regionStride =
            IRMath::divCeil(maxSingleVoxels, kPerAxisStrideAlignElems) * kPerAxisStrideAlignElems;
        IRRender::createNamedResource<Buffer>(
            "PerAxisCompactedVoxelIndices",
            nullptr,
            static_cast<size_t>(3) * regionStride * sizeof(std::uint32_t),
            BUFFER_STORAGE_DYNAMIC,
            BufferTarget::SHADER_STORAGE,
            kBufferIndex_CompactedVoxelIndices
        );
        IRRender::createNamedResource<Buffer>(
            "PerAxisIndirectDispatchParams",
            nullptr,
            static_cast<size_t>(3) * kPerAxisSsboAlignBytes,
            BUFFER_STORAGE_DYNAMIC,
            BufferTarget::SHADER_STORAGE,
            kBufferIndex_IndirectDispatchParams
        );

        // Fog-of-war cull placeholder: a 1×1 all-visible texture bound at
        // image slot 0 of the compact dispatch for any canvas without a real
        // C_CanvasFogOfWar. Seeded visible so it is harmless even if the shader's
        // imageSize<=1 short-circuit were ever removed; in practice the shader
        // never samples it.
        IRRender::createNamedResource<Texture2D>(
            "FogCullVisiblePlaceholder",
            TextureKind::TEXTURE_2D,
            1,
            1,
            TextureFormat::RG32UI,
            TextureWrap::CLAMP_TO_EDGE,
            TextureFilter::NEAREST
        );
        {
            const IRPrefab::Fog::FogWindowTexel visibleTexel{kFogStateVisible, kFogChannelDefault};
            IRRender::getNamedResource<Texture2D>("FogCullVisiblePlaceholder")
                ->subImage2D(
                    0,
                    0,
                    1,
                    1,
                    PixelDataFormat::RG_INTEGER,
                    PixelDataType::UINT32,
                    &visibleTexel
                );
        }

        // Analytic vision-circle UBO for the compact's fog cull. Aliases slot 27
        // (kBufferIndex_FogObservers) like FOG_TO_TRIXEL's own observer UBO; bound
        // transiently for the compact dispatch and rebound by LIGHTING_TO_TRIXEL
        // before its own use (the rebind-before-use discipline). Seeded count-0 so
        // a non-fog canvas's compact never reads stale circles.
        IRRender::createNamedResource<Buffer>(
            "FogCullObservers",
            nullptr,
            sizeof(FrameDataFogObservers),
            BUFFER_STORAGE_DYNAMIC,
            BufferTarget::UNIFORM,
            kBufferIndex_FogObservers
        );
        {
            const FrameDataFogObservers zeroObservers{};
            IRRender::getNamedResource<Buffer>("FogCullObservers")
                ->subData(0, sizeof(FrameDataFogObservers), &zeroObservers);
        }

        // Chunk-occlusion query buffer: a 32-byte header record
        // + one record per pool-chunk. Created on slot 25 like the per-axis
        // buffers (bound there transiently by the pre-pass); the restore below
        // returns slot 25 to the full compacted-index buffer for steady state.
        IRRender::createNamedResource<Buffer>(
            "ChunkOcclusionQueryBuffer",
            nullptr,
            static_cast<size_t>(maxVoxelPoolChunks + 1) * sizeof(ChunkOcclusionQuery),
            BUFFER_STORAGE_DYNAMIC,
            BufferTarget::SHADER_STORAGE,
            kBufferIndex_CompactedVoxelIndices
        );

        SystemId systemId = registerSystem<
            VOXEL_TO_TRIXEL_STAGE_1,
            C_VoxelPool,
            C_TriangleCanvasTextures,
            C_CanvasLocalRotation>("SingleVoxelToCanvasFirst");
        auto *p = getSystemParams<System<VOXEL_TO_TRIXEL_STAGE_1>>(systemId);
        p->compactProgram_ = IRRender::getNamedResource<ShaderProgram>("VoxelCompactProgram");
        p->currentHiZProgram_ = IRRender::getNamedResource<ShaderProgram>("VoxelCurrentHiZProgram");
        p->compactCeilingProgram_ =
            IRRender::getNamedResource<ShaderProgram>("VoxelCompactCeilingProgram");
        p->cellCompactProgram_ =
            IRRender::getNamedResource<ShaderProgram>("PerAxisCellCompactProgram");
        p->cellFinalizeProgram_ =
            IRRender::getNamedResource<ShaderProgram>("PerAxisCellFinalizeProgram");
        p->cellClearProgram_ = IRRender::getNamedResource<ShaderProgram>("PerAxisCellClearProgram");
        p->perAxisStoreProgram_ =
            IRRender::getNamedResource<ShaderProgram>("SingleVoxelPerAxisStore");
        p->perAxisWinnerResolveProgram_ =
            IRRender::getNamedResource<ShaderProgram>("SingleVoxelPerAxisWinnerResolve");
        p->perAxisColorProgram_ = IRRender::getNamedResource<ShaderProgram>("SingleVoxel2PerAxis");
        p->overflowAppendProgram_ =
            IRRender::getNamedResource<ShaderProgram>("SingleVoxelOverflowAppend");
        p->occluderReduceProgram_ =
            IRRender::getNamedResource<ShaderProgram>("PerAxisOccluderReduceProgram");
        p->stage1Program_ = IRRender::getNamedResource<ShaderProgram>("SingleVoxelProgram1");
        p->stage1FeederProgram_ =
            IRRender::getNamedResource<ShaderProgram>("SingleVoxelProgram1Feeder");
        p->overflowSortProgram_ =
            IRRender::getNamedResource<ShaderProgram>("PerAxisOverflowSortProgram");
        p->stage2Program_ = IRRender::getNamedResource<ShaderProgram>("SingleVoxel2");
        p->stage1WinnerResolveProgram_ =
            IRRender::getNamedResource<ShaderProgram>("SingleVoxelWinnerResolve");
        p->stage2WinnerProgram_ = IRRender::getNamedResource<ShaderProgram>("SingleVoxel2Winner");
        p->winnerPlaceholderBuf_ = IRRender::getNamedResource<Buffer>("PerAxisWinnerPlaceholder");
        p->overflowSortArgsBuf_ = IRRender::getNamedResource<Buffer>("OverflowSortArgs");
        p->overflowSortArgsCopyBuf_ = IRRender::getNamedResource<Buffer>("OverflowSortArgsCopy");
        p->revoxelizeProgram_ =
            IRRender::getNamedResource<ShaderProgram>("RevoxelizeDetachedProgram");
        p->revoxelizeParamsBuf_ =
            IRRender::getNamedResource<Buffer>("RevoxelizeDetachedParamsBuffer");
        p->frameDataBuf_ = IRRender::getNamedResource<Buffer>("SingleVoxelFrameData");
        p->voxelPosBuf_ = IRRender::getNamedResource<Buffer>("VoxelPositionBuffer");
        p->voxelColorBuf_ = IRRender::getNamedResource<Buffer>("VoxelColorBuffer");
        p->voxelActiveMaskBuf_ = IRRender::getNamedResource<Buffer>("VoxelActiveMaskBuffer");
        p->voxelEntityIdBuf_ = IRRender::getNamedResource<Buffer>("VoxelEntityIdBuffer");
        p->chunkVisBuf_ = IRRender::getNamedResource<Buffer>("ChunkVisibilityBuffer");
        p->sunFaceChunkVisBuf_ = IRRender::getNamedResource<Buffer>("SunFaceChunkVisibilityBuffer");
        p->indirectBuf_ = IRRender::getNamedResource<Buffer>("IndirectDispatchParams");
        p->indirectArgsBuf_ = IRRender::getNamedResource<Buffer>("IndirectDispatchArgs");
        p->cullStatsBuffers_.reserve(kMaxCullStatsSlots);
        p->perAxisIndirectArgsBuf_ =
            IRRender::getNamedResource<Buffer>("PerAxisIndirectDispatchArgs");
        p->compactedBuf_ = IRRender::getNamedResource<Buffer>("CompactedVoxelIndices");
        p->perAxisCompactedBuf_ =
            IRRender::getNamedResource<Buffer>("PerAxisCompactedVoxelIndices");
        p->perAxisIndirectBuf_ =
            IRRender::getNamedResource<Buffer>("PerAxisIndirectDispatchParams");
        p->perAxisRegionStride_ = regionStride;
        p->occlusionProgram_ = IRRender::getNamedResource<ShaderProgram>("ChunkOcclusionProgram");
        p->winnerCountProgram_ =
            IRRender::getNamedResource<ShaderProgram>("VoxelWinnerCountProgram");
        p->winnerSeenBuf_ = IRRender::getNamedResource<Buffer>("VoxelWinnerSeen");
        p->chunkOcclusionQueryBuf_ =
            IRRender::getNamedResource<Buffer>("ChunkOcclusionQueryBuffer");
        p->maxPoolChunks_ = maxVoxelPoolChunks;
        p->fogCullPlaceholder_ = IRRender::getNamedResource<Texture2D>("FogCullVisiblePlaceholder");
        p->fogObserverBuf_ = IRRender::getNamedResource<Buffer>("FogCullObservers");
        // The per-axis buffers were created with the 25/26 bind indices, which
        // displaced the full compact buffers' steady-state binding. Restore
        // 25/26 to the full buffers; the per-axis buffers are re-bound onto
        // 25/26 transiently (via bindRange) only inside dispatchPerAxisCanvases.
        p->compactedBuf_->bindBase(
            BufferTarget::SHADER_STORAGE,
            kBufferIndex_CompactedVoxelIndices
        );
        p->indirectBuf_->bindBase(
            BufferTarget::SHADER_STORAGE,
            kBufferIndex_IndirectDispatchParams
        );
        // Intra-tick sub-stage timing: this system is deliberately NOT
        // tagged for the per-system GpuStageTimingObserver. A single per-tick
        // bracket bundles compact + clear + stage-1 + stage-2 into one opaque
        // `voxelStage1` value that cannot attribute the individual costs. Instead
        // the per-canvas tick brackets each of its four dispatch groups with a
        // GpuSubStageScope, filling the `canvasClear` / `voxelCompact` /
        // `voxelStage1` / `voxelStage2` rows individually. Not tagging here
        // leaves the device timestamp attachment slot free for the sub-scopes
        // to reuse during this tick.
        return systemId;
    }
};

} // namespace IRSystem

namespace IRPrefab::SunShadow {

// gate instrument — the shadow-feeder CLASSIFY pad.
//
// These live here rather than in `sun_shadow_constants.hpp` (which owns the
// rest of `IRPrefab::SunShadow`) because that header is INCLUDED by this one:
// resolving `System<VOXEL_TO_TRIXEL_STAGE_1>` from the constants header would
// close an include cycle. `engine/prefabs/CLAUDE.md` §"Component method rules"
// names this case, and the in-tree shape for a findSystem-resolved handle is
// the `IRPrefab::<Feature>::` block at the bottom of the system's own header —
// `IRPrefab::VoxelTransform::allocator()` (system_update_voxel_positions_gpu.hpp)
// and `IRPrefab::JointTransform::system()` (system_update_joint_matrices.hpp).
//
// The pad is DIAGNOSTIC-ONLY: it exists so `scripts/feeder-margin-verify.py`
// can positive-fire the depth-only-feeder skip, which is otherwise
// unobservable at the shipped margin. Default 0 ⇒ no render behaviour changes.
namespace detail {

// The VOXEL_TO_TRIXEL_STAGE_1 params instance, or nullptr when the system was
// never created (registration self-wires the SystemName -> SystemId
// registry, so there is no setter to forget). Callers treat nullptr as
// "nothing to configure / nothing to report".
inline IRSystem::System<IRSystem::VOXEL_TO_TRIXEL_STAGE_1> *voxelToTrixelStage1() {
    const IRSystem::SystemId systemId = IRSystem::findSystem(IRSystem::VOXEL_TO_TRIXEL_STAGE_1);
    if (systemId == IRSystem::kNullSystemId) {
        return nullptr;
    }
    return IRSystem::getSystemParams<IRSystem::System<IRSystem::VOXEL_TO_TRIXEL_STAGE_1>>(systemId);
}

} // namespace detail

// Sets the test-only iso-texel pad applied to the shadow-feeder classify box
// (`frameData_.visibleIsoBounds_`) and to nothing else. Positive widens the
// box (off-screen feeders in the widened band become visibles); negative
// shrinks it (on-screen winners become feeders). 0 restores shipped behaviour.
// Call AFTER the system has been created — the id resolves through
// `IRSystem::findSystem`, so there is nothing to bind to before that.
inline void setFeederClassifyPadIso(int padIso) {
    if (auto *p = detail::voxelToTrixelStage1()) {
        p->feederClassifyPadIso_ = padIso;
    }
}

inline int feederClassifyPadIso() {
    auto *p = detail::voxelToTrixelStage1();
    return p ? p->feederClassifyPadIso_ : 0;
}

// True when the LAST rendered frame classified against a non-empty off-screen
// shadow-feeder ring on at least one non-detached canvas, measured at the
// UNPADDED boxes (so it reads the same in every pad arm). This is the
// non-vacuity witness for a widened-pad adequacy measurement: with an empty
// ring there are no feeders to promote, so "0 changed pixels" says nothing
// about whether the margin is adequate. False when the system was never
// created.
inline bool feederClassifyRingNonEmpty() {
    auto *p = detail::voxelToTrixelStage1();
    return p != nullptr && p->frameShadowFeederRingNonEmpty_;
}

} // namespace IRPrefab::SunShadow

namespace IRPrefab::PerAxisCanvas {

// Whether the overflow append rejects the faces the occluder prepass proves
// hidden; on unless IR_PERAXIS_OVERFLOW_REJECT_DISABLE was set at start-up.
// Off, the lane holds every exposed cardinal-store loser. For a pipeline that
// writes the camera between this system and TRIXEL_TO_FRAMEBUFFER, for a
// fixture whose subject reaches the lane's relight or fog pass only as hidden
// faces, and for A/B triage. Returns false, changing nothing, when VOXEL_TO_TRIXEL_STAGE_1
// has not been created yet: a caller that must hold the setting from the first
// rotating frame calls it after the system exists and checks the result.
inline bool setOverflowRejectionEnabled(bool enabled) {
    auto *p = IRPrefab::SunShadow::detail::voxelToTrixelStage1();
    if (p == nullptr) {
        return false;
    }
    p->overflowRejectionDisabled_ = !enabled;
    return true;
}

} // namespace IRPrefab::PerAxisCanvas

#endif /* SYSTEM_VOXEL_TO_TRIXEL_H */
