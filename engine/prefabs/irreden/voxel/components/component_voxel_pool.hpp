#ifndef COMPONENT_VOXEL_POOL_H
#define COMPONENT_VOXEL_POOL_H

#include <irreden/ir_job.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/job/dispatch_order.hpp>
#include <irreden/render/ir_render_types.hpp>
#include <irreden/render/voxel_pool_allocation.hpp>

#include <irreden/render/components/component_voxel.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <limits>
#include <type_traits>

using namespace IRMath;
using IREntity::EntityId;

namespace IRComponents {

// Each mask word covers `kVoxelActiveMaskBits` consecutive voxel slots.
// CPU-side storage is `std::vector<uint32_t>`; the GPU compact shader
// reads the same memory through a `uint activeMask[]` SSBO at
// `kBufferIndex_VoxelActiveMask`.
constexpr std::size_t kVoxelActiveMaskBits = 32;

struct ChunkBounds {
    vec2 isoMin_ = vec2(std::numeric_limits<float>::max());
    vec2 isoMax_ = vec2(std::numeric_limits<float>::lowest());
    // Nearest raster-cell iso depth (x+y+z = pos3DtoDistance) of the chunk's
    // live voxels, in the same projection as isoMin_/isoMax_. Consumed by the
    // chunk-occlusion pre-pass as the chunk's front-most
    // depth for the Hi-Z compare. Only the cardinal `rebuildChunkBounds` path
    // fills it (the only path the cull is enabled on); other paths leave the
    // sentinel and their chunks are flagged not cull-eligible.
    float minDepth_ = std::numeric_limits<float>::max();

    void expand(vec2 isoPos) {
        isoMin_ = IRMath::min(isoMin_, isoPos);
        isoMax_ = IRMath::max(isoMax_, isoPos);
    }

    void reset() {
        isoMin_ = vec2(std::numeric_limits<float>::max());
        isoMax_ = vec2(std::numeric_limits<float>::lowest());
        minDepth_ = std::numeric_limits<float>::max();
    }
};

// Static (camera-independent) world-space AABB of a chunk's live voxels.
// Cached once per allocation/position change so the continuous-yaw cull can
// recover a chunk's iso bounds by projecting 8 corners under the live yaw
// (`IRMath::isoAABBOfWorldAABBUnderYaw`) — O(chunks)/frame — instead of
// re-projecting every voxel every frame.
struct ChunkWorldBounds {
    vec3 worldMin_ = vec3(std::numeric_limits<float>::max());
    vec3 worldMax_ = vec3(std::numeric_limits<float>::lowest());

    void expand(vec3 worldPos) {
        worldMin_ = IRMath::min(worldMin_, worldPos);
        worldMax_ = IRMath::max(worldMax_, worldPos);
    }

    // A chunk with no live voxels keeps the inverted sentinel.
    bool empty() const {
        return worldMin_.x > worldMax_.x;
    }
};

// One independently posed span of a detached re-voxelize pool: a hosted voxel
// set resampled into the pool's shared dest lattice under its own rotation and
// translation, both in the owning canvas's model frame.
struct VoxelCellGroup {
    std::size_t start_ = 0;
    std::size_t count_ = 0;
    vec4 rotation_ = vec4(0.0f, 0.0f, 0.0f, 1.0f);
    vec3 translation_ = vec3(0.0f);
};

namespace detail {

// Sort @p ranges and merge, in place, entries that overlap or are separated
// by at most @p minGap elements, each clamped to [0, limit); entries wholly
// past the limit are dropped.
inline void coalesceRanges(
    std::vector<std::pair<std::size_t, std::size_t>> &ranges, std::size_t limit, std::size_t minGap
) {
    std::sort(ranges.begin(), ranges.end());
    std::size_t out = 0;
    for (const auto &[start, count] : ranges) {
        if (start >= limit) {
            break;
        }
        const std::size_t end = IRMath::min(start + count, limit);
        if (out > 0 && start <= ranges[out - 1].first + ranges[out - 1].second + minGap) {
            auto &open = ranges[out - 1];
            open.second = IRMath::max(open.second, end - open.first);
            continue;
        }
        ranges[out++] = {start, end - start};
    }
    ranges.resize(out);
}

} // namespace detail

// Names one pool's contents for a consumer that retains what it derived from
// them. A pool's address and revision counters cannot: a replacement can take
// the address, and two pools written alike count alike. A move carries the
// identity along with the storage. A copy starts a new one, because the two
// pools' revisions advance independently from then on.
class VoxelPoolIdentity {
  public:
    // A consumer holds the token itself, which keeps it from being reissued to
    // a later pool.
    using Token = std::shared_ptr<const std::byte>;

    VoxelPoolIdentity()
        : m_token{std::make_shared<const std::byte>()} {}
    VoxelPoolIdentity(const VoxelPoolIdentity &)
        : VoxelPoolIdentity{} {}
    VoxelPoolIdentity(VoxelPoolIdentity &&) noexcept = default;
    VoxelPoolIdentity &operator=(const VoxelPoolIdentity &) {
        return *this = VoxelPoolIdentity{};
    }
    VoxelPoolIdentity &operator=(VoxelPoolIdentity &&) noexcept = default;

    const Token &token() const {
        return m_token;
    }

  private:
    Token m_token;
};

// A moved pool keeps its borrowers. A copied pool binds its own arrays on
// first use, after the vectors have been copied.
struct VoxelPoolView {
    std::unique_ptr<IRRender::VoxelPoolAllocation> arrays_;

    VoxelPoolView() = default;
    VoxelPoolView(const VoxelPoolView &) {}
    VoxelPoolView(VoxelPoolView &&) noexcept = default;
    VoxelPoolView &operator=(const VoxelPoolView &other) {
        if (this != &other) {
            arrays_.reset();
        }
        return *this;
    }
    VoxelPoolView &operator=(VoxelPoolView &&) noexcept = default;
};

struct C_VoxelPool {
  public:
    enum class FogCarrierPolicy : std::uint8_t {
        UNMANAGED = 0,
        FIELD,
        BODY,
    };

    // Cardinal store tie-possibility signal. TRUE when the single-
    // canvas store's (iso pixel, encoded depth) key may stop being a bijection
    // of this pool's live voxels — any live voxel off the integer lattice
    // (|pos − round(pos)| > the snapNearIntegerVoxelPosition epsilon), any two
    // live voxels sharing a roundHalfUp cell, or any GPU-transformed slot
    // (its world position is authored GPU-side and generically fractional).
    // Recomputed by VOXEL_TO_TRIXEL_STAGE_1 on frames whose CPU position
    // upload changed binding 5 (see recomputeStoreTiesPossible there) — static
    // scenes scan once at seed. When set, the winner-election dispatch + the
    // winner-guarded stage 2 replace the default cardinal stage 2 so the
    // colour/entity-id planes stay deterministic among equal-key faces;
    // lattice pools keep the default programs and dispatch count.
    bool storeTiesPossible_ = false;

    C_VoxelPool(ivec3 numVoxels)
        : m_voxelPoolSize{numVoxels.x * numVoxels.y * numVoxels.z}
        , m_voxelPoolSize3D{numVoxels}
        , m_voxelPositions{}
        , m_voxelPositionsOffset{}
        , m_voxelPositionsGlobal{}
        , m_voxelColors{}
        , m_entityIdsDirty{true}
        , m_chunkBoundsDirty{true} {

        m_voxelPositions.assign(m_voxelPoolSize, IRRender::VoxelGpuPosition{vec3(0, 0, 0), 0.0f});
        m_voxelPositionsOffset.assign(m_voxelPoolSize, vec3(0, 0, 0));
        m_voxelPositionsGlobal.assign(
            m_voxelPoolSize,
            IRRender::VoxelGpuPosition{vec3(0, 0, 0), 0.0f}
        );
        m_voxelColors.assign(m_voxelPoolSize, C_Voxel{Color{0, 0, 0, 0}});
        m_voxelEntities.assign(m_voxelPoolSize, IREntity::kNullEntity);

        // Every voxel starts CPU-direct (static); a voxel set opts into GPU
        // transform indirection by pointing its range at an EntityTransformBuffer
        // slot via `setTransformIndexForRange`.
        m_voxelTransformIndices.assign(m_voxelPoolSize, IRRender::kVoxelTransformStatic);
        m_gpuTransformCounts.assign(
            static_cast<std::size_t>(IRMath::divCeil(m_voxelPoolSize, IRRender::kVoxelChunkSize)),
            0u
        );

        const std::size_t maskWords =
            (static_cast<std::size_t>(m_voxelPoolSize) + kVoxelActiveMaskBits - 1) /
            kVoxelActiveMaskBits;
        m_activeMask.assign(maskWords, 0u);
    }

    C_VoxelPool() {}

    const IRRender::VoxelPoolAllocation &arrayView() {
        if (!m_view.arrays_) {
            m_view.arrays_ =
                std::make_unique<IRRender::VoxelPoolAllocation>(IRRender::VoxelPoolAllocation{
                    0,
                    m_voxelPositions,
                    m_voxelPositionsOffset,
                    m_voxelPositionsGlobal,
                    m_voxelColors
                });
        }
        return *m_view.arrays_;
    }

    IRRender::VoxelPoolAllocation allocateVoxels(unsigned int size) {
        auto freeSpan = findFreeSpan(size);
        if (freeSpan.has_value()) {
            size_t startIndex = freeSpan->first;
            IRE_LOG_DEBUG("Reusing existing span from {} to {}", startIndex, startIndex + size - 1);
            m_freeSpanLookup[size].erase(*freeSpan);
            if (m_freeSpanLookup[size].empty()) {
                m_freeSpanLookup.erase(size);
            }
            return commitAllocation(startIndex, size);
        }

        if (size <= static_cast<unsigned int>(m_voxelPoolSize - m_voxelPoolIndex)) {
            size_t startIndex = static_cast<size_t>(m_voxelPoolIndex);
            m_voxelPoolIndex += size;
            IRE_LOG_DEBUG("Allocated voxels from {} to {}", startIndex, m_voxelPoolIndex - 1);
            return commitAllocation(startIndex, size);
        }

        IR_ASSERT(false, "Ran out of voxels");

        return IRRender::VoxelPoolAllocation{
            0,
            std::span<IRRender::VoxelGpuPosition>{},
            std::span<vec3>{},
            std::span<IRRender::VoxelGpuPosition>{},
            std::span<C_Voxel>{}
        };
    }

    // Reports whether allocateVoxels(size) can reuse an exact free span or
    // extend the never-allocated tail without mutating either allocator state.
    bool canAllocateVoxels(unsigned int size) const {
        return findFreeSpan(size).has_value() ||
               size <= static_cast<unsigned int>(m_voxelPoolSize - m_voxelPoolIndex);
    }

    void deallocateVoxels(size_t startIndex, size_t size) {
        IR_ASSERT(
            startIndex + size <= static_cast<size_t>(m_voxelPoolSize),
            "deallocateVoxels out of bounds: startIndex={}, size={}, poolSize={}",
            startIndex,
            size,
            m_voxelPoolSize
        );
        for (size_t i = 0; i < size; i++) {
            m_voxelColors[startIndex + i].color_ = Color{0, 0, 0, 0};
        }
        queueRecordRange(startIndex, size);
        clearActiveMaskRange(startIndex, size);

        std::fill(
            m_voxelEntities.begin() + startIndex,
            m_voxelEntities.begin() + startIndex + size,
            IREntity::kNullEntity
        );
        m_entityIdsDirty = true;
        markCullBoundsDirty(startIndex, size);

        // A freed slot is CPU-direct again. The transform indices outlive the
        // span otherwise, and a static set seeded into the recycled span would
        // have its binding-5 positions rewritten by the prepass from a slot it
        // never owned while the static flush skips it. Gated on a real change
        // so a pool with no GPU-transformed sets never queues a re-seed.
        const auto rangeBegin = m_voxelTransformIndices.begin() + startIndex;
        const bool anyDynamic = std::any_of(rangeBegin, rangeBegin + size, [](std::uint32_t idx) {
            return idx != IRRender::kVoxelTransformStatic;
        });
        if (anyDynamic) {
            setTransformIndexForRange(startIndex, size, IRRender::kVoxelTransformStatic);
        }

        // A freed span stops being a cell group in the same call: the pose was
        // posted earlier this frame, and a group left behind would resample a
        // set that now lives elsewhere, drawing it twice.
        std::erase_if(m_cellGroups, [startIndex](const VoxelCellGroup &group) {
            return group.start_ == startIndex;
        });

        updateFreeSpanLookup(startIndex, size);
        if (m_allocatedSpanCount > 0) {
            --m_allocatedSpanCount;
        }
        m_residentSlotCount -= IRMath::min(m_residentSlotCount, size);
        ++m_contentGeneration;
    }

    // Cell groups of a detached re-voxelize pool. The pose producer clears the
    // list and posts every hosted set's span and pose once per frame. A pool
    // that has never been posted to is one implicit group over its whole live
    // prefix, posed by the canvas rotation; once a group is posted the pool
    // resamples exactly the posted spans, so a host whose last part left draws
    // nothing instead of resampling the freed slots.
    void clearCellGroups() {
        m_cellGroups.clear();
    }

    bool hostsCellGroups() const {
        return m_hostsCellGroups;
    }

    // Every posted group is a distinct allocated span, so a list sized to the
    // live span count takes the frame's posts without growing. The pose
    // producer calls it once per frame, outside its per-part tick.
    void reserveCellGroups() {
        m_cellGroups.reserve(m_allocatedSpanCount);
    }

    void postCellGroup(const VoxelCellGroup &group) {
        IR_ASSERT(
            group.count_ > 0 &&
                group.start_ + group.count_ <= static_cast<std::size_t>(m_voxelPoolSize),
            "postCellGroup out of bounds: start={}, count={}, poolSize={}",
            group.start_,
            group.count_,
            m_voxelPoolSize
        );
        const auto position = std::lower_bound(
            m_cellGroups.begin(),
            m_cellGroups.end(),
            group.start_,
            [](const VoxelCellGroup &existing, std::size_t start) {
                return existing.start_ < start;
            }
        );
        IR_ASSERT(
            position == m_cellGroups.end() || position->start_ != group.start_,
            "postCellGroup: span starting at {} was posted twice this frame",
            group.start_
        );
        m_cellGroups.insert(position, group);
        m_hostsCellGroups = true;
    }

    const std::vector<VoxelCellGroup> &getCellGroups() const {
        return m_cellGroups;
    }

    std::vector<IRRender::VoxelGpuPosition> &getPositions() {
        return m_voxelPositions;
    }
    std::vector<vec3> &getPositionOffsets() {
        return m_voxelPositionsOffset;
    }
    std::vector<IRRender::VoxelGpuPosition> &getPositionGlobals() {
        return m_voxelPositionsGlobal;
    }
    std::vector<C_Voxel> &getColors() {
        return m_voxelColors;
    }

    const std::vector<IRRender::VoxelGpuPosition> &getPositions() const {
        return m_voxelPositions;
    }

    const std::vector<vec3> &getPositionOffsets() const {
        return m_voxelPositionsOffset;
    }

    const std::vector<IRRender::VoxelGpuPosition> &getPositionGlobals() const {
        return m_voxelPositionsGlobal;
    }

    const std::vector<C_Voxel> &getColors() const {
        return m_voxelColors;
    }

    int getVoxelPoolSize() const {
        return m_voxelPoolSize;
    }
    int getLiveVoxelCount() const {
        return m_voxelPoolIndex;
    }
    // Slots inside spans handed out and not yet freed, and the high-water mark
    // of that count. Freed spans waiting for an exact-size reuse count in
    // neither, so `getLiveVoxelCount() - residentSlotCount()` is the stranded
    // slot total under the exact-fit allocator.
    std::size_t residentSlotCount() const {
        return m_residentSlotCount;
    }
    std::size_t peakResidentSlotCount() const {
        return m_peakResidentSlotCount;
    }
    // Advances on every allocateVoxels / deallocateVoxels and every
    // markRecordsChanged. A consumer caching slot content keys on this: a freed
    // span is reused whole by the next allocation of the same size, so a
    // different set can take over an identical (start, count) without the live
    // count moving, and an in-place edit moves neither.
    std::uint64_t getContentGeneration() const {
        return m_contentGeneration;
    }
    // Advances on every nonempty `markCullBoundsDirty`, so on every position
    // or alpha write, and is never consumed. `getContentGeneration` misses a
    // moved voxel and this misses a record-only edit: a consumer retaining
    // state derived from the slots compares both, with `lifetimeIdentity`.
    std::uint64_t getOccupancyRevision() const {
        return m_occupancyRevision;
    }
    const VoxelPoolIdentity &lifetimeIdentity() const {
        return m_lifetimeIdentity;
    }
    // Notify an in-place rewrite of resident voxel records (color, alpha,
    // material, flags, bone, layer, reserved) in slots [start, start + count):
    // queues the range for the GPU record upload and advances the content
    // generation. `C_VoxelSetNew`'s mutators call it; a raw writer to
    // getColors() owns the call — VOXEL_TO_TRIXEL_STAGE_1 uploads only queued
    // ranges, and its assert-build audit fails on an unqueued write.
    // Main thread only; a worker-thread writer stages its range and queues it
    // from the system's endTick.
    void markRecordsChanged(std::size_t start, std::size_t count) {
        queueRecordRange(start, count);
        ++m_contentGeneration;
    }
    // Rangeless form: queues the whole live prefix.
    void markRecordsChanged() {
        markRecordsChanged(0, static_cast<std::size_t>(m_voxelPoolIndex));
    }

    void setFogCarrierPolicy(FogCarrierPolicy policy, std::uint8_t bodyFactor = 0) {
        const std::uint8_t factor = policy == FogCarrierPolicy::BODY ? bodyFactor : 0;
        if (m_fogCarrierPolicy == policy && m_fogBodyFactor == factor) {
            return;
        }
        m_fogCarrierPolicy = policy;
        m_fogBodyFactor = factor;
        applyFogCarrierPolicy(
            std::span<C_Voxel>{
                m_voxelColors.data(),
                static_cast<std::size_t>(m_voxelPoolIndex),
            }
        );
        markRecordsChanged();
    }

    void applyFogCarrierPolicy(std::span<C_Voxel> records) const {
        if (m_fogCarrierPolicy == FogCarrierPolicy::UNMANAGED) {
            return;
        }
        for (C_Voxel &voxel : records) {
            VoxelReserved::setFogCarrier(
                voxel,
                m_fogCarrierPolicy == FogCarrierPolicy::BODY,
                m_fogBodyFactor
            );
        }
    }

    FogCarrierPolicy fogCarrierPolicy() const {
        return m_fogCarrierPolicy;
    }

    std::uint8_t fogBodyFactor() const {
        return m_fogBodyFactor;
    }
    ivec3 getVoxelPoolSize3D() const {
        return m_voxelPoolSize3D;
    }

    // Per-trixel-priority aggregate. Maintained push-at-mutation by the
    // C_VoxelSetNew priority mutators (changeVoxelPriority / changeVoxelPriorityAll
    // adjust by their delta; onDestroy releases the set's contribution) — never a
    // per-voxel scan. Read once per frame by VOXEL_TO_TRIXEL_STAGE_1 to stamp the
    // canvas's C_TriangleCanvasTextures::anyPerTrixelPriority_, which gates the
    // finalization shader's entity-id decode read. Clamped at 0 so a stray
    // over-decrement can't wrap negative (conservative-TRUE keeps correctness
    // regardless; the clamp just protects the FALSE fast-path signal).
    void adjustPerTrixelPriorityVoxelCount(int delta) {
        m_perTrixelPriorityVoxelCount = IRMath::max(0, m_perTrixelPriorityVoxelCount + delta);
    }
    bool hasPerTrixelPriority() const {
        return m_perTrixelPriorityVoxelCount > 0;
    }

    void setEntityIdForRange(size_t startIdx, size_t count, EntityId entityId) {
        IR_ASSERT(
            startIdx + count <= m_voxelEntities.size(),
            "setEntityIdForRange out of bounds: startIdx={}, count={}, poolSize={}",
            startIdx,
            count,
            m_voxelEntities.size()
        );
        // The entity-id carrier steals high-word bits (priority tier, fog
        // cut-face, fog BODY class + factor — everything outside
        // IRRender::kEntityIdHighWordMask). A live id that sets one would decode
        // as a carrier flag AND a corrupted picked id — guard the invariant once
        // per set (entity ids are allocation counters far below 2^60).
        // Debug-only; compiled out in release.
        IR_ASSERT(
            (static_cast<std::uint32_t>(entityId >> 32) & ~IRRender::kEntityIdHighWordMask) == 0,
            "entity id {} sets entity-id carrier bits (high-word mask {:#x})",
            entityId,
            IRRender::kEntityIdHighWordMask
        );
        std::fill(
            m_voxelEntities.begin() + startIdx,
            m_voxelEntities.begin() + startIdx + count,
            entityId
        );
        m_entityIdsDirty = true;
    }

    const std::vector<EntityId> &getEntityIds() const {
        return m_voxelEntities;
    }

    bool isEntityIdsDirty() const {
        return m_entityIdsDirty;
    }

    void clearEntityIdsDirty() {
        m_entityIdsDirty = false;
    }

    int getChunkCount() const {
        return (m_voxelPoolIndex + IRRender::kVoxelChunkSize - 1) / IRRender::kVoxelChunkSize;
    }

    std::vector<ChunkBounds> &getChunkBounds() {
        return m_chunkBounds;
    }

    void prepareChunkWorldBounds() {
        const int chunkCount = getChunkCount();
        const bool fullDebt =
            m_chunkWorldBoundsDirty || static_cast<int>(m_chunkWorldBounds.size()) != chunkCount;
        m_chunkWorldBounds.resize(static_cast<std::size_t>(chunkCount));
        if (!fullDebt) {
            return;
        }
        m_chunkCullPending.resize(static_cast<std::size_t>(chunkCount), 0u);
        for (int chunk = 0; chunk < chunkCount; ++chunk) {
            std::uint8_t &flags = m_chunkCullPending[static_cast<std::size_t>(chunk)];
            if ((flags & kCullPendingWorld) == 0) {
                m_pendingWorldChunks.push_back(static_cast<std::size_t>(chunk));
                flags |= kCullPendingWorld;
            }
        }
        m_chunkWorldBoundsDirty = false;
    }

    bool isChunkWorldBoundsCurrent(std::size_t chunk) const {
        return !m_chunkWorldBoundsDirty && chunk < m_chunkWorldBounds.size() &&
               chunk < m_chunkCullPending.size() &&
               (m_chunkCullPending[chunk] & kCullPendingWorld) == 0;
    }

    const ChunkWorldBounds &chunkWorldBounds(std::size_t chunk) const {
        IR_ASSERT(isChunkWorldBoundsCurrent(chunk), "chunkWorldBounds reads stale chunk {}", chunk);
        return m_chunkWorldBounds[chunk];
    }

    std::size_t refreshOldestChunkWorldBounds(std::size_t budget) {
        prepareChunkWorldBounds();
        const std::size_t chunkCount = static_cast<std::size_t>(getChunkCount());
        // The selected chunks overwrite the entries this call consumes, so the
        // batch needs no list of its own.
        const std::size_t batchStart = m_pendingWorldChunkRead_;
        std::size_t selected = 0;
        while (m_pendingWorldChunkRead_ < m_pendingWorldChunks.size() && selected < budget) {
            const std::size_t chunk = m_pendingWorldChunks[m_pendingWorldChunkRead_++];
            if (chunk >= m_chunkCullPending.size() ||
                (m_chunkCullPending[chunk] & kCullPendingWorld) == 0) {
                continue;
            }
            m_chunkCullPending[chunk] &= static_cast<std::uint8_t>(~kCullPendingWorld);
            if (chunk < chunkCount) {
                m_pendingWorldChunks[batchStart + selected] = chunk;
                ++selected;
            }
        }
        const ChunkBatchWork work = rebuildListedChunks(
            std::span<const std::size_t>(m_pendingWorldChunks).subspan(batchStart, selected),
            [this](int chunk) { storeChunkWorldBounds(chunk); }
        );
        m_cullRebuildCounters.worldChunks_ += work.chunks_;
        m_cullRebuildCounters.worldSlots_ += work.slots_;
        if (m_pendingWorldChunkRead_ == m_pendingWorldChunks.size()) {
            m_pendingWorldChunks.clear();
            m_pendingWorldChunkRead_ = 0;
        } else if (m_pendingWorldChunkRead_ >= m_pendingWorldChunks.size() / 2) {
            m_pendingWorldChunks.erase(
                m_pendingWorldChunks.begin(),
                m_pendingWorldChunks.begin() + static_cast<std::ptrdiff_t>(m_pendingWorldChunkRead_)
            );
            m_pendingWorldChunkRead_ = 0;
        }
        return selected;
    }

    std::size_t worldBoundsRefreshQueueStorageSize() const {
        return m_pendingWorldChunks.size();
    }

    // Cull work owed and not yet paid: chunks pending for the cardinal cache,
    // and chunks pending for the world cache (the stale world boxes the light
    // occlusion grid refreshes from it). A cardinal chunk an owed whole-cache
    // rebuild will cover is the camera's debt and is not counted. O(chunks):
    // for a fixture's warm-up check and tests, never a per-frame engine path.
    struct CullDebt {
        std::size_t cardinalChunks_ = 0;
        std::size_t worldChunks_ = 0;
    };

    CullDebt pendingCullDebt() const {
        CullDebt debt;
        for (const std::uint8_t flags : m_chunkCullPending) {
            debt.cardinalChunks_ += (flags & kCullPendingCardinal) != 0 ? 1u : 0u;
            debt.worldChunks_ += (flags & kCullPendingWorld) != 0 ? 1u : 0u;
        }
        if (m_chunkBoundsDirty) {
            debt.cardinalChunks_ = 0;
        }
        if (m_chunkWorldBoundsDirty) {
            debt.worldChunks_ = static_cast<std::size_t>(getChunkCount());
        }
        return debt;
    }

    // @p useContinuousYaw (smooth camera Z-yaw): while the per-axis
    // canvases are active the framebuffer scatter rasterizes voxels at their
    // CONTINUOUS yawed iso position, so the chunk-visibility gate must project
    // the same way — the cardinal-snapped chunk bounds otherwise drop off-center
    // chunks mid-rotation. The continuous-yaw bounds change every frame, so
    // they bypass the cardinal-index cache and force a fresh recompute on the
    // next cardinal-path call. A non-null spatialView uses the full camera
    // basis instead of yaw; the world-AABB cache remains camera-independent.
    void rebuildChunkBounds(
        CardinalIndex cardinalIndex = CardinalIndex::k0,
        bool useContinuousYaw = false,
        float visualYaw = 0.0f,
        const IRMath::OrthographicViewBasis *spatialView = nullptr
    ) {
        const auto projectBounds = [&](vec3 worldMin, vec3 worldMax) {
            return projectContinuousBounds(worldMin, worldMax, visualYaw, spatialView);
        };
        // Detached re-voxelize pool: the GPU scatter compute owns
        // binding 5, so the CPU global mirror does not track the per-frame
        // rotation. Drive the chunk-visibility gate from the conservative
        // origin-centered world-AABB seeded once at allocation (a sphere that
        // bounds the solid under EVERY rotation) instead of the stale mirror.
        // The pool is small and re-rasterized whole, so every chunk gets the same
        // projected iso bound — a per-chunk bound would buy nothing. Bypasses the
        // cardinal cache: the bound is rotation-independent, so it never drifts.
        if (m_staticReVoxelizeBound.has_value()) {
            m_boundsProjection = BoundsProjection::STATIC;
            const int chunkCount = getChunkCount();
            m_chunkBounds.assign(chunkCount, ChunkBounds{});
            // Cell-anchor shift: the raster projects cell positions
            // half a cell toward the origin under yaw, so the gate's bound
            // translates the same way to keep covering the rendered mass.
            const IsoBounds2D iso = projectBounds(
                m_staticReVoxelizeBound->worldMin_,
                m_staticReVoxelizeBound->worldMax_
            );
            for (ChunkBounds &cb : m_chunkBounds) {
                cb.isoMin_ = iso.min_;
                cb.isoMax_ = iso.max_;
            }
            // The static bound satisfies cardinal queries without reading the CPU
            // mirror. Clear its pending bits or isRangeVisible admits every chunk
            // forever. Leave world bits for ensureChunkWorldBounds to satisfy.
            dropPendingChunks(m_pendingCardinalChunks, kCullPendingCardinal);
            return;
        }

        const int chunkCount = getChunkCount();

        if (useContinuousYaw || spatialView != nullptr) {
            m_boundsProjection = BoundsProjection::CONTINUOUS;
            m_boundsYaw = visualYaw;
            m_boundsSpatialView = spatialView != nullptr
                                      ? std::optional<IRMath::OrthographicViewBasis>(*spatialView)
                                      : std::nullopt;
            m_chunkBounds.assign(static_cast<std::size_t>(chunkCount), ChunkBounds{});
            // Closed-form O(chunks) cull region: project each chunk's
            // cached static world-AABB under the live yaw instead of
            // re-projecting every voxel. The 8-corner projection is a
            // conservative superset of the per-voxel iso bounds
            // (`pos3DtoPos2DIsoYawed` is linear), so the gate over-includes
            // rather than dropping on-screen chunks. The world-AABB cache is
            // rebuilt (O(voxels)) only when voxel positions actually change
            // (alloc/dealloc, in-place rewrites signalled via
            // `markCullBoundsDirty`), so a static world under a rotating
            // camera pays only O(chunks)/frame here.
            ensureChunkWorldBounds(chunkCount);
            for (int c = 0; c < chunkCount; ++c) {
                const ChunkWorldBounds &wb = m_chunkWorldBounds[c];
                if (wb.empty())
                    continue; // leave the inverted sentinel → chunk never visible
                // Cell-anchor shift — matches the compact cull's
                // anchored per-voxel projection, keeping this gate a
                // conservative superset of the per-voxel iso bounds.
                const IsoBounds2D iso = projectBounds(wb.worldMin_, wb.worldMax_);
                m_chunkBounds[c].isoMin_ = iso.min_;
                m_chunkBounds[c].isoMax_ = iso.max_;
            }
            // Never cache a per-frame yaw snapshot in the iso bounds; force the
            // next cardinal-path call to rebuild rather than trust stale
            // continuous bounds. (The world-AABB cache is yaw-independent and
            // stays valid across yaw frames — only position changes evict it.)
            m_chunkBoundsDirty = true;
            // Every chunk's bounds were just derived from current world bounds,
            // so this branch owns the cardinal pending state isRangeVisible
            // reads; the dirty flag still hands the cardinal cache a full
            // rebuild. The world bits were consumed by ensureChunkWorldBounds.
            dropPendingChunks(m_pendingCardinalChunks, kCullPendingCardinal);
            return;
        }

        m_boundsProjection = BoundsProjection::CARDINAL;

        // Cardinal-index, yaw-branch, and chunk-count changes invalidate all
        // chunks; in-place position/alpha writes invalidate only their ranges.
        const bool cardinalChanged = cardinalIndex != m_lastBoundsCardinalIndex;
        const bool fullRebuild = m_chunkBoundsDirty || cardinalChanged ||
                                 static_cast<int>(m_chunkBounds.size()) != chunkCount;
        if (!fullRebuild && m_pendingCardinalChunks.empty()) {
            return;
        }
        m_chunkBounds.resize(static_cast<std::size_t>(chunkCount));
        const auto rebuildChunk = [this, cardinalIndex](int chunk) {
            m_chunkBounds[static_cast<std::size_t>(chunk)] =
                reduceCardinalChunkBounds(chunk, cardinalIndex);
        };
        const ChunkBatchWork work =
            fullRebuild ? rebuildEveryChunk(rebuildChunk)
                        : rebuildListedChunks(m_pendingCardinalChunks, rebuildChunk);
        m_cullRebuildCounters.cardinalChunks_ += work.chunks_;
        m_cullRebuildCounters.cardinalSlots_ += work.slots_;
        if (fullRebuild) {
            m_cullRebuildCounters.wholeCacheSlots_ += work.slots_;
        }
        // Consume ONLY the cardinal bit: the world-AABB consumer runs on
        // different frames and must still see these chunks as pending.
        dropPendingChunks(m_pendingCardinalChunks, kCullPendingCardinal);
        m_lastBoundsCardinalIndex = cardinalIndex;
        m_chunkBoundsDirty = false;
    }

    // Notify completed position or alpha writes to slots [start, start + count).
    // Both cull caches derive from these inputs. Notifications coalesce per
    // kVoxelChunkSize chunk; zero count is a no-op. This carries no previous-pose
    // snapshot and limits recomputation to the affected chunks.
    void markCullBoundsDirty(std::size_t start, std::size_t count) {
        if (count == 0) {
            return;
        }
        // The write witness and the revision count here, at the producer, before
        // the chunk pending bit deduplicates the range and before a cache
        // consumes it.
        ++m_cullRebuildCounters.writeNotifications_;
        ++m_occupancyRevision;
        markCullChunksPending(start, count);
    }

  private:
    // The body of `markCullBoundsDirty`, kept apart so the counting entry
    // stays small enough to inline into every set mutator.
    void markCullChunksPending(std::size_t start, std::size_t count) {
        const std::size_t poolSize = static_cast<std::size_t>(m_voxelPoolSize);
        // Overflow-safe bounds check: `start + count` can wrap on a bad call.
        IR_ASSERT(
            start <= poolSize && count <= poolSize - start,
            "markCullBoundsDirty out of bounds: start={}, count={}, poolSize={}",
            start,
            count,
            m_voxelPoolSize
        );
        const std::size_t firstChunk = start / IRRender::kVoxelChunkSize;
        const std::size_t lastChunk = (start + count - 1) / IRRender::kVoxelChunkSize;
        if (m_chunkCullPending.size() <= lastChunk) {
            m_chunkCullPending.resize(lastChunk + 1, 0u);
        }
        for (std::size_t c = firstChunk; c <= lastChunk; ++c) {
            markCullChunkPending(c);
        }
    }

  public:
    // Work counters increment once per rebuilt chunk, never per voxel.
    // They expose cache locality without per-voxel telemetry on the hot path.
    struct CullRebuildCounters {
        std::size_t cardinalChunks_ = 0;
        std::size_t cardinalSlots_ = 0;
        std::size_t worldChunks_ = 0;
        std::size_t worldSlots_ = 0;
        // The part of both slot counts rebuilt by a whole-cache sweep: a
        // cardinal change, a cardinal frame after a continuous-yaw one, a
        // chunk-count change or the first build. A sweep also absorbs the
        // chunks writes left pending, so this and the write-driven work can
        // overlap; the write witness below is the record of the writes.
        std::size_t wholeCacheSlots_ = 0;
        // Position and alpha write notifications (`markCullBoundsDirty`
        // calls), counted at the producer: no pending-bit dedup, queue
        // saturation or cache rebuild can mask one.
        std::size_t writeNotifications_ = 0;
    };

    // Consume-on-read: one engine consumer per frame, VOXEL_TO_TRIXEL_STAGE_1's
    // run witness, which every reader of the profile report shares.

    [[nodiscard]] CullRebuildCounters consumeCullRebuildCounters() {
        const CullRebuildCounters counters = m_cullRebuildCounters;
        m_cullRebuildCounters = CullRebuildCounters{};
        return counters;
    }

    // Seed the conservative origin-centered world-AABB used by the detached
    // re-voxelize cull path. @p halfExtents are the authored solid's
    // per-axis half-extents about the pool origin; the bound is the cube
    // [-r, r]^3 with r = |halfExtents| (the farthest corner's distance from the
    // origin), which contains the solid under any rotation. Seeded ONCE at pool
    // allocation by SYSTEM_REBUILD_DETACHED_VOXELS — it never changes per frame,
    // so the GPU compute that rewrites binding 5 doesn't need a CPU mirror for
    // the cull. Setting this switches rebuildChunkBounds onto its static-bound
    // branch; leaving it unset (every non-re-voxelize pool) is byte-identical.
    void setStaticReVoxelizeBound(vec3 halfExtents) {
        const float r = IRMath::length(halfExtents);
        m_staticReVoxelizeBound = ChunkWorldBounds{vec3(-r), vec3(r)};
    }

    bool hasStaticReVoxelizeBound() const {
        return m_staticReVoxelizeBound.has_value();
    }

    // Cull query: true if any chunk overlapping the pool slot range
    // [startIdx, startIdx + count) has an iso-space AABB that intersects
    // `viewport`. Reads the chunk bounds as last computed by
    // `rebuildChunkBounds` (driven by the render pipeline) — a caller in
    // the UPDATE pipeline gets a one-frame-lagged but self-consistent
    // answer (both the bounds and the cull viewport are last-render state).
    // Chunk granularity is conservative: a chunk shared by several voxel
    // sets reports visible if ANY of its voxels are in view, so the gate
    // over-rebuilds rather than dropping geometry. Fail-safe: returns true
    // when the bounds aren't available yet (pre-first-render) or the range
    // runs past the computed chunk set, so geometry is never silently
    // culled before bounds exist. The intersection test mirrors
    // `buildChunkVisibilityMask` in `voxel_pool_upload.hpp`.
    bool
    isRangeVisible(std::size_t startIdx, std::size_t count, const IsoBounds2D &viewport) const {
        if (count == 0) {
            return false;
        }
        if (m_chunkBounds.empty()) {
            return true;
        }
        const std::size_t firstChunk = startIdx / IRRender::kVoxelChunkSize;
        const std::size_t lastChunk = (startIdx + count - 1) / IRRender::kVoxelChunkSize;
        for (std::size_t c = firstChunk; c <= lastChunk; ++c) {
            if (c >= m_chunkBounds.size()) {
                return true;
            }
            // Admit pending ranges conservatively: UPDATE movers run before render
            // rebuilds bounds. A stale rejection can prevent the mover from ever
            // bringing an edited set back into view.
            if (c < m_chunkCullPending.size() &&
                (m_chunkCullPending[c] & kCullPendingCardinal) != 0) {
                return true;
            }
            const ChunkBounds &cb = m_chunkBounds[c];
            if (viewport.overlapsAABB(cb.isoMin_, cb.isoMax_)) {
                return true;
            }
        }
        return false;
    }

    // Cull query for a world AABB of voxel-cell centres that the pool has not
    // stored yet, such as where a set's current transform will write it.
    // Projects with the convention of the last `rebuildChunkBounds` branch,
    // so the answer is comparable to `isRangeVisible` against the same
    // viewport. True before the first rebuild (the same fail-safe); false on
    // a static re-voxelize pool, whose rotation-independent stored bound
    // already answers for every pose.
    bool isWorldBoundsVisible(vec3 worldMin, vec3 worldMax, const IsoBounds2D &viewport) const {
        IsoBounds2D iso{};
        switch (m_boundsProjection) {
        case BoundsProjection::NONE:
            return true;
        case BoundsProjection::STATIC:
            return false;
        case BoundsProjection::CARDINAL: {
            // The cardinal rotation maps an axis-aligned box to one; the plain
            // per-voxel cardinal projection applies no half-cell shift.
            const vec3 a = IRMath::rotateCardinalZ(worldMin, m_lastBoundsCardinalIndex);
            const vec3 b = IRMath::rotateCardinalZ(worldMax, m_lastBoundsCardinalIndex);
            iso = IRMath::isoAABBOfWorldAABBUnderYaw(IRMath::min(a, b), IRMath::max(a, b), 0.0f);
            break;
        }
        case BoundsProjection::CONTINUOUS:
            iso = projectContinuousBounds(
                worldMin,
                worldMax,
                m_boundsYaw,
                m_boundsSpatialView.has_value() ? &*m_boundsSpatialView : nullptr
            );
            break;
        }
        return viewport.overlapsAABB(iso.min_, iso.max_);
    }

    // Active-slot mask: 1 bit per pool slot, mirroring `m_voxelColors[i].color_.alpha_ != 0`.
    // The GPU compact shader at `c_voxel_visibility_compact.{glsl,metal}` reads this in place
    // of the per-voxel alpha test. CPU storage is `std::vector<uint32_t>`; the
    // shader binds it as `uint activeMask[]` at `kBufferIndex_VoxelActiveMask`.
    const std::vector<std::uint32_t> &getActiveMask() const {
        return m_activeMask;
    }
    std::size_t getActiveMaskSizeBytes() const {
        return m_activeMask.size() * sizeof(std::uint32_t);
    }

    // Read-and-clear the per-frame active-mask-mutation signal. Consumed
    // once per tick by VOXEL_TO_TRIXEL_STAGE_1 to fold an activation-only edit
    // (activate/deactivate/carve/fillPlane/reshape — none of which queue a
    // position range) into the `storeTiesPossible_` recompute trigger, so a
    // voxel activated onto an already-occupied roundHalfUp cell re-arms the
    // cardinal winner election instead of leaving the last-writer-wins race.
    [[nodiscard]] bool consumeActiveMaskChanged() {
        const bool changed = m_activeMaskChangedThisFrame;
        m_activeMaskChangedThisFrame = false;
        return changed;
    }

    void setActiveBit(std::size_t idx) {
        writeActiveBit(idx, true);
        queueMaskSlots(idx, 1);
        m_activeMaskChangedThisFrame = true;
        markCullBoundsDirty(idx, 1); // Alpha is a bounds input.
    }

    void clearActiveBit(std::size_t idx) {
        writeActiveBit(idx, false);
        queueMaskSlots(idx, 1);
        m_activeMaskChangedThisFrame = true;
        markCullBoundsDirty(idx, 1); // Alpha is a bounds input.
    }

    // Bulk variants for span-shaped mutations on `C_VoxelSetNew`: the partial-word
    // prefix and suffix are handled once and the middle words are mass-written
    // to all-ones / zeros, instead of one OR/AND per bit.
    void setActiveMaskRange(std::size_t start, std::size_t count) {
        setMaskRange(start, count, true);
    }

    void clearActiveMaskRange(std::size_t start, std::size_t count) {
        setMaskRange(start, count, false);
    }

    // Recompute the mask bits for `[start, start + count)` from the live
    // `m_voxelColors[i].color_.alpha_` values. Use after a span-shaped write
    // that mixes active and inactive slots (e.g. `C_VoxelSetNew`'s ctor fill
    // or `reshape`/`fillPlane`) — saves the caller from a per-voxel
    // `setActiveBit` / `clearActiveBit` choice.
    void resyncActiveMaskFromColors(std::size_t start, std::size_t count) {
        IR_ASSERT(
            start + count <= static_cast<std::size_t>(m_voxelPoolSize),
            "resyncActiveMaskFromColors out of bounds: start={}, count={}, poolSize={}",
            start,
            count,
            m_voxelPoolSize
        );
        if (count == 0) {
            return;
        }
        markCullBoundsDirty(start, count);
        queueMaskSlots(start, count);
        m_activeMaskChangedThisFrame = true;
        for (std::size_t i = 0; i < count; ++i) {
            const std::size_t idx = start + i;
            writeActiveBit(idx, m_voxelColors[idx].color_.alpha_ != 0);
        }
    }

    // Pending upload ranges for the record and active-mask GPU buffers, drained
    // by VOXEL_TO_TRIXEL_STAGE_1 (`flushPendingRecordUploads`). Records are
    // queued in slots, the mask in 32-bit words. Shaped like the position
    // queue: main-thread only, coalesced at flush, and a queue that reaches
    // its limit stops recording because the flusher uploads the whole live
    // prefix instead. An append that touches the previous entry extends it, so
    // a per-slot writer walking a span costs one entry. The ceiling admits the
    // tens of thousands of scattered slots that per-set fog restamps of
    // single-voxel sets queue in one frame.
    static constexpr std::size_t kMaxPendingUploadRanges = std::size_t{1} << 16;

    // The limit of a queue over an array of @p elementCount elements. The
    // append and the flusher must read the same limit: a queue that stopped
    // recording below the flusher's limit would lose ranges with no fallback.
    static constexpr std::size_t pendingUploadRangeLimit(std::size_t elementCount) {
        return IRMath::min(elementCount, kMaxPendingUploadRanges);
    }

    void queueRecordRange(std::size_t start, std::size_t count) {
        IR_ASSERT(
            start <= static_cast<std::size_t>(m_voxelPoolSize) &&
                count <= static_cast<std::size_t>(m_voxelPoolSize) - start,
            "queueRecordRange out of bounds: start={}, count={}, poolSize={}",
            start,
            count,
            m_voxelPoolSize
        );
        appendPendingRange(m_pendingRecordRanges, m_voxelColors.size(), start, count);
    }

    const std::vector<std::pair<size_t, size_t>> &getPendingRecordRanges() const {
        return m_pendingRecordRanges;
    }
    std::vector<std::pair<size_t, size_t>> &getPendingRecordRanges() {
        return m_pendingRecordRanges;
    }
    const std::vector<std::pair<size_t, size_t>> &getPendingMaskWordRanges() const {
        return m_pendingMaskWordRanges;
    }
    std::vector<std::pair<size_t, size_t>> &getPendingMaskWordRanges() {
        return m_pendingMaskWordRanges;
    }
    void clearPendingRecordUploads() {
        m_pendingRecordRanges.clear();
        m_pendingMaskWordRanges.clear();
    }

    // Bound on the queued position ranges between two flushes. A queue that
    // reaches it is sorted and merged in place, so repeated and overlapping
    // notifications (catch-up updates re-queue the same spans) cost no
    // capacity. Only a queue that still holds more than half the bound of
    // disjoint ranges saturates: the flusher then revisits every CPU-owned
    // slot, and GPU-transform-owned slots keep the transform prepass output.
    static constexpr std::size_t kMaxPendingPositionRanges = std::size_t{1} << 16;
    // The transform-index queue's consumer reads only whether it is empty
    // (`UPDATE_VOXEL_POSITIONS_GPU` re-seeds the whole binding), so its
    // bound is independent of the position queue's.
    static constexpr std::size_t kMaxPendingTransformIndexRanges = 8192;

    // Queue a slice of position-globals to upload to the GPU position
    // SSBO on the next `flushPendingPositionRanges` call. Mirrors the
    // pending-list-flush pattern documented in `cpp-ecs.md`: the
    // mutating system (UPDATE_VOXEL_SET_CHILDREN) queues the affected
    // slice; the GPU-buffer-owning system (VOXEL_TO_TRIXEL_STAGE_1)
    // coalesces contiguous queued ranges into one batched upload.
    // Saturation switches the flusher to a scan of all CPU-owned
    // positions — see `flushPendingPositionRanges`.
    void queuePositionRange(size_t startIdx, size_t count) {
        if (count == 0) {
            return;
        }
        // Invalidate before upload saturation can return: the flusher may drop
        // or coalesce ranges and runs after the chunk-mask rebuild.
        markCullBoundsDirty(startIdx, count);
        if (m_positionRangesSaturated) {
            return;
        }
        if (!m_pendingPositionRanges.empty()) {
            auto &[lastStart, lastCount] = m_pendingPositionRanges.back();
            if (startIdx >= lastStart && startIdx <= lastStart + lastCount) {
                lastCount = IRMath::max(lastCount, startIdx + count - lastStart);
                return;
            }
        }
        if (m_pendingPositionRanges.size() >= kMaxPendingPositionRanges) {
            coalescePendingPositionRanges();
            if (m_pendingPositionRanges.size() > kMaxPendingPositionRanges / 2) {
                m_positionRangesSaturated = true;
                return;
            }
        }
        m_pendingPositionRanges.emplace_back(startIdx, count);
    }

    // Sort the queued position ranges and merge every overlapping or
    // touching pair, in place. Gaps between ranges stay unqueued.
    void coalescePendingPositionRanges() {
        detail::coalesceRanges(
            m_pendingPositionRanges,
            static_cast<std::size_t>(m_voxelPoolSize),
            0
        );
    }

    // True once the queue held more disjoint ranges than its bound allows;
    // the queued ranges no longer cover every write. Cleared with the queue.
    bool positionRangesSaturated() const {
        return m_positionRangesSaturated;
    }

    const std::vector<std::pair<size_t, size_t>> &getPendingPositionRanges() const {
        return m_pendingPositionRanges;
    }

    std::vector<std::pair<size_t, size_t>> &getPendingPositionRanges() {
        return m_pendingPositionRanges;
    }

    void clearPendingPositionRanges() {
        m_pendingPositionRanges.clear();
        m_positionRangesSaturated = false;
    }

    // Per-voxel GPU transform-slot index, consumed by UPDATE_VOXEL_POSITIONS_GPU
    // (packed into the `.w` lane of the local-position buffer,
    // kBufferIndex_LocalVoxelPositions = 17). Defaults to `kVoxelTransformStatic`
    // for every voxel, so an untouched pool leaves the GPU prepass a no-op and
    // binding 5 fully CPU-owned. A voxel set marks its range GPU-dynamic by
    // pointing it at an EntityTransformBuffer slot.
    const std::vector<std::uint32_t> &getTransformIndices() const {
        return m_voxelTransformIndices;
    }

    bool chunkHasGpuTransforms(std::size_t chunk) const {
        return m_gpuTransformCounts[chunk] != 0;
    }

    // Point a voxel range at a GPU transform slot (or back at
    // `kVoxelTransformStatic`). Queues the slice for upload via the same
    // pending-range flush the positions use — set once at voxel-set creation,
    // so a static scene queues nothing and pays zero bytes/frame.
    void setTransformIndexForRange(size_t startIdx, size_t count, std::uint32_t transformIndex) {
        if (count == 0) {
            return;
        }
        IR_ASSERT(
            startIdx + count <= m_voxelTransformIndices.size(),
            "setTransformIndexForRange out of bounds: startIdx={}, count={}, poolSize={}",
            startIdx,
            count,
            m_voxelTransformIndices.size()
        );
        IR_ASSERT(
            transformIndex == IRRender::kVoxelTransformStatic ||
                transformIndex < static_cast<std::uint32_t>(IRRender::kMaxGpuVoxelTransforms),
            "setTransformIndexForRange: transformIndex={} out of range (kMaxGpuVoxelTransforms={})",
            transformIndex,
            IRRender::kMaxGpuVoxelTransforms
        );
        for (std::size_t i = startIdx; i < startIdx + count; ++i) {
            setTransformIndex(i, transformIndex);
        }
        if (m_pendingTransformIndexRanges.size() < kMaxPendingTransformIndexRanges) {
            m_pendingTransformIndexRanges.emplace_back(startIdx, count);
        }
    }

    // Per-voxel variant of `setTransformIndexForRange` for skeletal bone→slot
    // seeding: voxel `startIdx + i` points at
    // `indices[i]`, so each voxel of one set can follow a different joint slot.
    // Queues the same pending-range flush.
    void setTransformIndicesForRange(size_t startIdx, std::span<const std::uint32_t> indices) {
        if (indices.empty()) {
            return;
        }
        IR_ASSERT(
            startIdx + indices.size() <= m_voxelTransformIndices.size(),
            "setTransformIndicesForRange out of bounds: startIdx={}, count={}, poolSize={}",
            startIdx,
            indices.size(),
            m_voxelTransformIndices.size()
        );
        // Caller guarantees every index satisfies kVoxelTransformStatic || <
        // kMaxGpuVoxelTransforms. The per-index assert enforces the same invariant as
        // setTransformIndexForRange in debug builds.
        for (std::size_t i = 0; i < indices.size(); ++i) {
            IR_ASSERT(
                indices[i] == IRRender::kVoxelTransformStatic ||
                    indices[i] < static_cast<std::uint32_t>(IRRender::kMaxGpuVoxelTransforms),
                "setTransformIndicesForRange: indices[{}]={} out of range "
                "(kMaxGpuVoxelTransforms={})",
                i,
                indices[i],
                IRRender::kMaxGpuVoxelTransforms
            );
        }
        for (std::size_t i = 0; i < indices.size(); ++i) {
            setTransformIndex(startIdx + i, indices[i]);
        }
        if (m_pendingTransformIndexRanges.size() < kMaxPendingTransformIndexRanges) {
            m_pendingTransformIndexRanges.emplace_back(startIdx, indices.size());
        }
    }

    const std::vector<std::pair<size_t, size_t>> &getPendingTransformIndexRanges() const {
        return m_pendingTransformIndexRanges;
    }

    std::vector<std::pair<size_t, size_t>> &getPendingTransformIndexRanges() {
        return m_pendingTransformIndexRanges;
    }

    void clearPendingTransformIndexRanges() {
        m_pendingTransformIndexRanges.clear();
    }

  private:
    // Zero-initialized so the default ctor leaves a consistently-EMPTY pool;
    // every bounds assert (`markCullBoundsDirty`) reads it. The ivec3 ctor's
    // init list overrides this.
    int m_voxelPoolSize = 0;
    // 3D pool dimensions, kept alongside the scalar count. Read by the detached
    // re-voxelize footprint cap (subdivisionCap), so it must be initialized —
    // either via the ivec3 numVoxels ctor or the {0,0,0} default initializer.
    ivec3 m_voxelPoolSize3D{0, 0, 0};
    bool m_entityIdsDirty = true;
    bool m_chunkBoundsDirty = true;
    CardinalIndex m_lastBoundsCardinalIndex = CardinalIndex::k0;
    // The projection the stored chunk bounds are in, recorded by every
    // `rebuildChunkBounds` branch for `isWorldBoundsVisible`.
    enum class BoundsProjection : std::uint8_t {
        NONE,
        CARDINAL,
        CONTINUOUS,
        STATIC,
    };
    BoundsProjection m_boundsProjection = BoundsProjection::NONE;
    float m_boundsYaw = 0.0f;
    std::optional<IRMath::OrthographicViewBasis> m_boundsSpatialView;

    std::vector<EntityId> m_voxelEntities;
    VoxelPoolView m_view;
    std::vector<IRRender::VoxelGpuPosition> m_voxelPositions;
    std::vector<vec3> m_voxelPositionsOffset;
    std::vector<IRRender::VoxelGpuPosition> m_voxelPositionsGlobal;
    std::vector<C_Voxel> m_voxelColors;
    std::vector<std::uint32_t> m_activeMask;
    // Set by any active-mask mutation (setActiveBit / clearActiveBit /
    // setActiveMaskRange / clearActiveMaskRange, hence resyncActiveMaskFromColors),
    // consumed+cleared once per frame by VOXEL_TO_TRIXEL_STAGE_1 via
    // consumeActiveMaskChanged(). This is NOT a GPU-sync dirty flag (the mask
    // upload is driven by `m_pendingMaskWordRanges`): it gates only the
    // CPU-side tie-possibility recompute — the "did an activation change" analog
    // of `positionsChanged = !m_pendingPositionRanges.empty()`, which likewise
    // re-triggers the scan without owning any GPU upload. Push-at-mutation,
    // consume-once — the sanctioned pattern per .claude/rules/cpp-ecs.md, not a
    // per-frame CPU→GPU sync gate.
    bool m_activeMaskChangedThisFrame = false;
    std::map<size_t, std::set<std::pair<size_t, size_t>>> m_freeSpanLookup;
    std::vector<ChunkBounds> m_chunkBounds;
    // Cached static (camera-independent) world-AABB per chunk, projected under
    // the live yaw by the continuous-yaw cull. Rebuilt only when voxel
    // positions change, so a static world under a rotating camera skips the
    // per-voxel re-projection entirely.
    std::vector<ChunkWorldBounds> m_chunkWorldBounds;
    bool m_chunkWorldBoundsDirty = true;
    // One byte per chunk: bit 0 owes cardinal bounds, bit 1 world bounds.
    // Consumers run on different frames and clear only their own bit.
    static constexpr std::uint8_t kCullPendingCardinal = 1u;
    static constexpr std::uint8_t kCullPendingWorld = 2u;
    static constexpr std::uint8_t kCullPendingBoth = kCullPendingCardinal | kCullPendingWorld;
    std::vector<std::uint8_t> m_chunkCullPending;
    // Chunk indices whose corresponding bit is set, so a consumer walks its
    // pending set instead of scanning the flag array. A chunk is appended only
    // on the 0 -> 1 transition of its bit, so each active suffix carries no
    // duplicates and overlapping notifications coalesce. The world reader
    // advances through its prefix without shifting the remaining debt.
    // Capacity is retained across frames (cleared, never shrunk) — the steady
    // state allocates nothing.
    std::vector<std::size_t> m_pendingCardinalChunks;
    std::vector<std::size_t> m_pendingWorldChunks;
    std::size_t m_pendingWorldChunkRead_ = 0;
    CullRebuildCounters m_cullRebuildCounters{};
    // Conservative origin-centered world-AABB for a detached re-voxelize pool.
    // Set once by setStaticReVoxelizeBound; when present, rebuildChunkBounds
    // ignores the (GPU-owned, CPU-stale) per-voxel globals and projects this
    // instead. nullopt for every other pool → byte-identical cull.
    std::optional<ChunkWorldBounds> m_staticReVoxelizeBound;
    // Per-frame queue of position-global slices whose CPU contents were
    // rewritten since the last GPU flush. Drained + coalesced by
    // VOXEL_TO_TRIXEL_STAGE_1; capacity is preserved across frames so
    // a steady-state moving scene avoids per-frame allocation.
    std::vector<std::pair<size_t, size_t>> m_pendingPositionRanges;
    bool m_positionRangesSaturated = false;
    // Record slots and active-mask words rewritten since the last GPU flush;
    // see `queueRecordRange`. Reserved to their limit with the first span.
    std::vector<std::pair<size_t, size_t>> m_pendingRecordRanges;
    std::vector<std::pair<size_t, size_t>> m_pendingMaskWordRanges;
    // Per-voxel GPU transform-slot index (see `setTransformIndexForRange`).
    std::vector<std::uint32_t> m_voxelTransformIndices;
    // Push-maintained count per pool chunk. CPU cardinal bounds cannot describe
    // GPU-transformed positions, so the chunk occlusion pass excludes any chunk
    // whose count is nonzero while the exact per-voxel refine remains active.
    std::vector<std::uint32_t> m_gpuTransformCounts;
    // Per-frame queue of transform-index slices that pack transform-slot indices
    // into the .w lane of binding 17 (kBufferIndex_LocalVoxelPositions);
    // mirrors `m_pendingPositionRanges`. Empty for static scenes.
    std::vector<std::pair<size_t, size_t>> m_pendingTransformIndexRanges;
    // Sorted by span start. Capacity is retained across the per-frame clear.
    std::vector<VoxelCellGroup> m_cellGroups;
    // Latched by the first posted group: a persistent mode of the pool, the
    // way `m_staticReVoxelizeBound` is, never cleared per frame.
    bool m_hostsCellGroups = false;
    // Spans handed out by allocateVoxels and not yet freed.
    std::size_t m_allocatedSpanCount = 0;
    std::size_t m_residentSlotCount = 0;
    std::size_t m_peakResidentSlotCount = 0;

    int m_voxelPoolIndex = 0;
    std::uint64_t m_contentGeneration = 0;
    std::uint64_t m_occupancyRevision = 0;
    VoxelPoolIdentity m_lifetimeIdentity;
    FogCarrierPolicy m_fogCarrierPolicy = FogCarrierPolicy::UNMANAGED;
    std::uint8_t m_fogBodyFactor = 0;

    void setTransformIndex(std::size_t index, std::uint32_t transformIndex) {
        const bool wasGpu = m_voxelTransformIndices[index] != IRRender::kVoxelTransformStatic;
        const bool isGpu = transformIndex != IRRender::kVoxelTransformStatic;
        std::uint32_t &chunkCount =
            m_gpuTransformCounts[index / static_cast<std::size_t>(IRRender::kVoxelChunkSize)];
        if (wasGpu != isGpu) {
            if (isGpu) {
                ++chunkCount;
            } else {
                --chunkCount;
            }
        }
        m_voxelTransformIndices[index] = transformIndex;
    }

    // Count of voxels in this pool carrying a non-zero per-trixel priority.
    // Maintained push-at-mutation via adjustPerTrixelPriorityVoxelCount (called by
    // the C_VoxelSetNew priority mutators + set teardown). hasPerTrixelPriority()
    // reads it once per frame in VOXEL_TO_TRIXEL_STAGE_1 to stamp the canvas.
    int m_perTrixelPriorityVoxelCount = 0;

    void noteResidentSlotsAllocated(std::size_t size) {
        m_residentSlotCount += size;
        m_peakResidentSlotCount = IRMath::max(m_peakResidentSlotCount, m_residentSlotCount);
    }

    void updateFreeSpanLookup(size_t startIndex, size_t size) {
        m_freeSpanLookup[size].insert({startIndex, size});
    }

    IRRender::VoxelPoolAllocation commitAllocation(std::size_t startIndex, std::size_t size) {
        // Entity creation can copy the pool and discard spare vector capacity.
        // Each list has one unread entry per chunk at most. The world reader
        // also retains a consumed prefix shorter than the unread suffix.
        const auto maxChunks =
            static_cast<std::size_t>(IRMath::divCeil(m_voxelPoolSize, IRRender::kVoxelChunkSize));
        m_chunkCullPending.reserve(maxChunks);
        m_pendingCardinalChunks.reserve(maxChunks);
        m_pendingWorldChunks.reserve(2 * maxChunks);

        ++m_allocatedSpanCount;
        noteResidentSlotsAllocated(size);
        ++m_contentGeneration;
        markCullBoundsDirty(startIndex, size);
        IRRender::VoxelPoolAllocation allocation{
            startIndex,
            std::span<IRRender::VoxelGpuPosition>{m_voxelPositions.data() + startIndex, size},
            std::span<vec3>{m_voxelPositionsOffset.data() + startIndex, size},
            std::span<IRRender::VoxelGpuPosition>{m_voxelPositionsGlobal.data() + startIndex, size},
            std::span<C_Voxel>{m_voxelColors.data() + startIndex, size}
        };
        applyFogCarrierPolicy(allocation.voxels_);
        reservePendingUploadRanges();
        queueAllocatedSpanUpload(startIndex, size);
        return allocation;
    }

    // Mark one chunk pending for BOTH caches. Both read the same two inputs
    // (position, alpha), so every notification arms both; the early-out makes
    // a repeat notification for an already-pending chunk ~free, which is what
    // keeps the per-voxel `setActiveBit` path's added cost negligible.
    void markCullChunkPending(std::size_t chunk) {
        std::uint8_t &flags = m_chunkCullPending[chunk];
        if (flags == kCullPendingBoth) {
            return;
        }
        if ((flags & kCullPendingCardinal) == 0) {
            m_pendingCardinalChunks.push_back(chunk);
            flags |= kCullPendingCardinal;
        }
        if ((flags & kCullPendingWorld) == 0) {
            m_pendingWorldChunks.push_back(chunk);
            flags |= kCullPendingWorld;
        }
    }

    // Clear one consumer's bit across its whole pending list, then empty it.
    void dropPendingChunks(std::vector<std::size_t> &pending, std::uint8_t bit) {
        for (const std::size_t c : pending) {
            m_chunkCullPending[c] &= static_cast<std::uint8_t>(~bit);
        }
        pending.clear();
    }

    // Iso bound of a world AABB under continuous yaw, or under the full camera
    // basis when @p spatialView is non-null. Both apply the raster's
    // half-cell anchor shift.
    static IsoBounds2D projectContinuousBounds(
        vec3 worldMin,
        vec3 worldMax,
        float visualYaw,
        const IRMath::OrthographicViewBasis *spatialView
    ) {
        if (spatialView == nullptr) {
            return IRMath::isoAABBOfWorldAABBUnderYaw(
                worldMin - vec3(0.5f),
                worldMax - vec3(0.5f),
                visualYaw
            );
        }
        const vec3 center = (worldMin + worldMax) * 0.5f - vec3(0.5f);
        const vec3 halfExtent = (worldMax - worldMin) * 0.5f;
        const vec2 isoCenter = IRMath::projectOrthographic(center, *spatialView);
        // Support extents contain all eight corners without per-voxel work.
        const vec2 isoHalf(
            IRMath::dot(IRMath::abs(spatialView->isoX_), halfExtent),
            IRMath::dot(IRMath::abs(spatialView->isoY_), halfExtent)
        );
        return IsoBounds2D{isoCenter - isoHalf, isoCenter + isoHalf};
    }

    // Half-open slot range backing @p chunk, clamped to the allocated prefix.
    // A chunk past the prefix yields an empty range, so it re-derives to the
    // inverted sentinel and reads as never-visible.
    std::pair<int, int> chunkSlotRange(int chunk) const {
        const int begin = chunk * IRRender::kVoxelChunkSize;
        const int end = IRMath::min(begin + IRRender::kVoxelChunkSize, m_voxelPoolIndex);
        return {begin, IRMath::max(begin, end)};
    }

    // The cardinal bound of @p chunk, from the position and color arrays alone:
    // job workers call it, so it touches no counter, queue or pending bit.
    ChunkBounds reduceCardinalChunkBounds(int chunk, CardinalIndex cardinalIndex) const {
        const auto [begin, end] = chunkSlotRange(chunk);
        ChunkBounds bounds;
        for (int i = begin; i < end; ++i) {
            if (m_voxelColors[i].color_.alpha_ == 0)
                continue;
            const vec3 rawPos = m_voxelPositionsGlobal[i].pos_;
            vec3 pos = rawPos;
            if (cardinalIndex != CardinalIndex::k0) {
                // Plain cardinal rotation — no lower-corner shift;
                // mirrors the stage-1/2 store cell and the compact cull.
                pos = IRMath::rotateCardinalZ(pos, cardinalIndex);
            }
            bounds.expand(IRMath::pos3DtoPos2DIso(pos));
            // Quantize in world space before the cardinal rotation so negative
            // half-ties match the raster cell selected by the GPU stages.
            const ivec3 rasterCell =
                IRMath::rotateCardinalZ(IRMath::roundVec3HalfUp(rawPos), cardinalIndex);
            bounds.minDepth_ = IRMath::min(
                bounds.minDepth_,
                static_cast<float>(IRMath::pos3DtoDistance(rasterCell))
            );
        }
        return bounds;
    }

    // The world bound of @p chunk, under the same worker contract as
    // `reduceCardinalChunkBounds`.
    ChunkWorldBounds reduceChunkWorldBounds(int chunk) const {
        const auto [begin, end] = chunkSlotRange(chunk);
        ChunkWorldBounds bounds;
        for (int i = begin; i < end; ++i) {
            if (m_voxelColors[i].color_.alpha_ == 0)
                continue;
            bounds.expand(m_voxelPositionsGlobal[i].pos_);
        }
        return bounds;
    }

    // What one batch re-derived, summed on the calling thread.
    struct ChunkBatchWork {
        std::size_t chunks_ = 0;
        std::size_t slots_ = 0;
    };

    // Counted in chunks of up to `kVoxelChunkSize` slots, each far heavier than
    // the rows the `ParallelTuning` defaults assume.
    static constexpr IRJob::ParallelTuning kChunkBatchTuning{
        .minItemsToParallelize_ = 64,
        .minChunk_ = 16,
    };

    // Run `rebuildItem(i)` for each i in [0, itemCount), on the job workers
    // when the batch is large enough. Items must write distinct cache entries.
    // A rebuild reached from a worker or from inside a dispatch body runs in
    // place, since a dispatch cannot nest.
    template <typename RebuildItem>
    static void dispatchChunkBatch(int itemCount, const RebuildItem &rebuildItem) {
        const auto rebuildRange = [&rebuildItem](int begin, int end) {
            for (int i = begin; i < end; ++i) {
                rebuildItem(i);
            }
        };
        if (!IRJob::isMainThread() || IRJob::detail::isInsideDispatch()) {
            rebuildRange(0, itemCount);
            return;
        }
        IRJob::parallelForAutoGrain(itemCount, rebuildRange, kChunkBatchTuning);
    }

    template <typename RebuildChunk>
    ChunkBatchWork rebuildEveryChunk(const RebuildChunk &rebuildChunk) const {
        const int chunkCount = getChunkCount();
        dispatchChunkBatch(chunkCount, rebuildChunk);
        return {static_cast<std::size_t>(chunkCount), static_cast<std::size_t>(m_voxelPoolIndex)};
    }

    // @p chunks holds no duplicates; entries past the allocated prefix are skipped.
    template <typename RebuildChunk>
    ChunkBatchWork rebuildListedChunks(
        std::span<const std::size_t> chunks, const RebuildChunk &rebuildChunk
    ) const {
        const std::size_t chunkCount = static_cast<std::size_t>(getChunkCount());
        dispatchChunkBatch(static_cast<int>(chunks.size()), [&](int i) {
            const std::size_t chunk = chunks[static_cast<std::size_t>(i)];
            if (chunk < chunkCount) {
                rebuildChunk(static_cast<int>(chunk));
            }
        });
        ChunkBatchWork work;
        for (const std::size_t chunk : chunks) {
            if (chunk < chunkCount) {
                const auto [begin, end] = chunkSlotRange(static_cast<int>(chunk));
                ++work.chunks_;
                work.slots_ += static_cast<std::size_t>(end - begin);
            }
        }
        return work;
    }

    void storeChunkWorldBounds(int chunk) {
        m_chunkWorldBounds[static_cast<std::size_t>(chunk)] = reduceChunkWorldBounds(chunk);
    }

    // World bounds are camera-independent and reusable across yaw frames.
    // Only initial construction and chunk-count changes require a full sweep;
    // position/alpha edits rebuild the pending chunks.
    void ensureChunkWorldBounds(int chunkCount) {
        const bool fullRebuild =
            m_chunkWorldBoundsDirty || static_cast<int>(m_chunkWorldBounds.size()) != chunkCount;
        if (!fullRebuild && m_pendingWorldChunks.empty()) {
            return;
        }
        m_chunkWorldBounds.resize(static_cast<std::size_t>(chunkCount));
        const auto rebuildChunk = [this](int chunk) { storeChunkWorldBounds(chunk); };
        const ChunkBatchWork work = fullRebuild
                                        ? rebuildEveryChunk(rebuildChunk)
                                        : rebuildListedChunks(
                                              std::span<const std::size_t>(m_pendingWorldChunks)
                                                  .subspan(m_pendingWorldChunkRead_),
                                              rebuildChunk
                                          );
        m_cullRebuildCounters.worldChunks_ += work.chunks_;
        m_cullRebuildCounters.worldSlots_ += work.slots_;
        if (fullRebuild) {
            m_cullRebuildCounters.wholeCacheSlots_ += work.slots_;
        }
        // Consume ONLY the world bit — the cardinal consumer may not have
        // run yet and must still see these chunks as pending.
        dropPendingChunks(m_pendingWorldChunks, kCullPendingWorld);
        m_pendingWorldChunkRead_ = 0;
        m_chunkWorldBoundsDirty = false;
    }

    void setMaskRange(std::size_t start, std::size_t count, bool value) {
        if (count == 0) {
            return;
        }
        IR_ASSERT(
            start + count <= static_cast<std::size_t>(m_voxelPoolSize),
            "setMaskRange out of bounds: start={}, count={}, poolSize={}",
            start,
            count,
            m_voxelPoolSize
        );
        m_activeMaskChangedThisFrame = true;
        markCullBoundsDirty(start, count);
        queueMaskSlots(start, count);
        const std::size_t end = start + count;
        std::size_t idx = start;
        // Partial-word prefix and a possible all-in-one-word path.
        while (idx < end && (idx % kVoxelActiveMaskBits) != 0) {
            writeActiveBit(idx, value);
            ++idx;
        }
        // Whole-word middle.
        while (idx + kVoxelActiveMaskBits <= end) {
            m_activeMask[idx / kVoxelActiveMaskBits] =
                value ? std::numeric_limits<std::uint32_t>::max() : 0u;
            idx += kVoxelActiveMaskBits;
        }
        // Partial-word suffix.
        while (idx < end) {
            writeActiveBit(idx, value);
            ++idx;
        }
    }

    // The single mask-word store every mask mutator ends in; callers queue the
    // word and notify bounds.
    void writeActiveBit(std::size_t idx, bool value) {
        IR_ASSERT(
            idx < static_cast<std::size_t>(m_voxelPoolSize),
            "active-mask write out of bounds: idx={}, poolSize={}",
            idx,
            m_voxelPoolSize
        );
        const std::uint32_t bit = std::uint32_t{1} << (idx % kVoxelActiveMaskBits);
        std::uint32_t &word = m_activeMask[idx / kVoxelActiveMaskBits];
        word = value ? (word | bit) : (word & ~bit);
    }

    void queueMaskSlots(std::size_t start, std::size_t count) {
        if (count == 0) {
            return;
        }
        const std::size_t firstWord = start / kVoxelActiveMaskBits;
        const std::size_t endWord =
            (start + count + kVoxelActiveMaskBits - 1) / kVoxelActiveMaskBits;
        appendPendingRange(
            m_pendingMaskWordRanges,
            m_activeMask.size(),
            firstWord,
            endWord - firstWord
        );
    }

    // A fresh or recycled span: its records and mask words reach the GPU even
    // when no writer touches them, since the shared buffers may hold another
    // pool's data past this pool's previous live prefix.
    void queueAllocatedSpanUpload(std::size_t start, std::size_t count) {
        queueRecordRange(start, count);
        queueMaskSlots(start, count);
    }

    // Reserving the limit keeps every later append free of allocation, from any
    // system's tick. It runs per span, not in the constructor: copying a pool
    // into its archetype row drops the spare capacity.
    void reservePendingUploadRanges() {
        m_pendingRecordRanges.reserve(pendingUploadRangeLimit(m_voxelColors.size()));
        m_pendingMaskWordRanges.reserve(pendingUploadRangeLimit(m_activeMask.size()));
    }

    static void appendPendingRange(
        std::vector<std::pair<size_t, size_t>> &ranges,
        std::size_t elementCount,
        std::size_t start,
        std::size_t count
    ) {
        if (count == 0 || ranges.size() >= pendingUploadRangeLimit(elementCount)) {
            return;
        }
        if (!ranges.empty()) {
            auto &[lastStart, lastCount] = ranges.back();
            if (start >= lastStart && start <= lastStart + lastCount) {
                lastCount = IRMath::max(lastCount, start + count - lastStart);
                return;
            }
        }
        ranges.emplace_back(start, count);
    }

    std::optional<std::pair<size_t, size_t>> findFreeSpan(size_t requestedSize) const {
        auto it = m_freeSpanLookup.find(requestedSize);
        if (it != m_freeSpanLookup.end()) {
            return *it->second.begin();
        }
        return std::nullopt;
    }
};

// Every `C_VoxelSetNew` holds spans into its pool's vectors, so the archetype
// column must relocate a pool by move: `std::vector` growth copies an element
// whose move constructor may throw, and a copy frees the storage those spans
// alias.
static_assert(std::is_nothrow_move_constructible_v<C_VoxelPool>);
} // namespace IRComponents

#endif /* COMPONENT_VOXEL_POOL_H */
