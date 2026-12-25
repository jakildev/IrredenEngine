#ifndef SYSTEM_UPDATE_VOXEL_SET_CHILDREN_H
#define SYSTEM_UPDATE_VOXEL_SET_CHILDREN_H

#include <irreden/voxel/components/component_voxel_set.hpp>
#include <irreden/voxel/components/component_voxel_pool.hpp>
#include <irreden/voxel/set_cull_gate.hpp>
#include <irreden/entity/components/component_world_transform.hpp>
#include <irreden/ir_job.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/render/active_canvas.hpp>
#include <irreden/render/cull_viewport_state.hpp>
#include <irreden/render/sun_shadow_constants.hpp>
#include <irreden/system/components/component_static.hpp>
#include <irreden/voxel/voxel_owner.hpp>

#include <cstddef>
#include <unordered_map>
#include <vector>

using namespace IRComponents;
using namespace IRMath;

namespace IRSystem {
template <> struct System<UPDATE_VOXEL_SET_CHILDREN> {
    // A deriving system for static residents (docs/design/static-residents.md):
    // it excludes C_Settled, so a settled entity's positions are written
    // and queued once, when it settles. The tick is whole-node so the
    // dynamic / settling decision is one branch per archetype node, never a
    // per-row test; it fans its rows out across the worker pool itself, in
    // `kGrainSize` chunks. The row bodies are thread-safe: `beginTick`
    // pre-resolves the pool lookup on the main thread and a per-worker
    // deferred merge covers the shared `queuePositionRange` vector.
    static constexpr int kGrainSize = kDefaultGrainSize;

    // One deferred `queuePositionRange` call. The pool's
    // `m_pendingPositionRanges.emplace_back` is the lone cross-set shared-
    // vector write in the tick, so workers stage into their own slot and the
    // main thread merges in `endTick` (the pending set is order-independent
    // downstream). Keyed by pool because the canvas→pool map spans every
    // canvas's pool, and different sets in one tick may target different pools.
    struct PendingRange {
        C_VoxelPool *pool_ = nullptr;
        std::size_t startIdx_ = 0;
        std::size_t count_ = 0;
        // GPU-transform-indirected sets update the CPU mirror without uploading
        // binding 5. Retain the real span for cull invalidation independently of
        // the upload decision.
        bool upload_ = false;
    };

    static void appendPendingRange(std::vector<PendingRange> &pending, PendingRange range) {
        if (!pending.empty()) {
            PendingRange &last = pending.back();
            if (last.pool_ == range.pool_ && last.upload_ == range.upload_ &&
                last.startIdx_ + last.count_ == range.startIdx_) {
                last.count_ += range.count_;
                return;
            }
        }
        pending.push_back(range);
    }

    // Resolved on the main thread in beginTick, read-only in the worker tick.
    // The workers never touch EntityManager's hash map (getComponent is not
    // worker-safe under PARALLEL_FOR — engine/system/CLAUDE.md).
    std::unordered_map<IREntity::EntityId, C_VoxelPool *> canvasToPool_;
    IREntity::EntityId activeCanvas_ = IREntity::kNullEntity;
    // Fast path for the dominant case (almost every set targets the active
    // canvas): skip the per-entity map lookup and read this cached pointer.
    // The map is only consulted for sets with an explicit canvasEntity_ override.
    C_VoxelPool *activePool_ = nullptr;
    // Null until a registration names C_Static; no node can hold it before.
    IREntity::ComponentId staticTag_ = IREntity::kNullComponent;

    // Per-worker pending-range accumulators, indexed by IRJob::workerId()
    // (slot 0 = main thread, 1..N = IRJob workers). Sized in beginTick;
    // capacity is retained across frames (cleared, never shrunk) so the
    // steady state is allocation-free.
    std::vector<std::vector<PendingRange>> pendingByWorker_;

    struct PoolArrays {
        C_VoxelPool *pool_ = nullptr;
        IRRender::VoxelGpuPosition *globals_ = nullptr;
        std::size_t globalCount_ = 0;
        const IRRender::VoxelGpuPosition *positions_ = nullptr;
        std::size_t positionCount_ = 0;
        const vec3 *offsets_ = nullptr;
        std::size_t offsetCount_ = 0;
    };

    // Cull viewport captured from the previous render frame (one-frame lag,
    // consistent with the GPU cull and invisible for camera pans). cullValid_
    // is false until the render pipeline produces a non-zero canvas size.
    bool cullValid_ = false;
    IsoBounds2D viewport_ = {};

    void beginTick() {
        // Pre-resolve every canvas → pool mapping on the main thread. One
        // pool per canvas entity (voxel/CLAUDE.md), so iterating C_VoxelPool
        // yields the complete map the workers read by canvas id. Cleared each
        // frame; the map capacity is reused.
        canvasToPool_.clear();
        IREntity::forEachComponent<C_VoxelPool>(
            [this](IREntity::EntityId &canvas, C_VoxelPool &pool) { canvasToPool_[canvas] = &pool; }
        );
        // Headless-safe snapshot (kNullEntity pre-canvas); a set with no
        // explicit canvasEntity_ falls back to this in the tick.
        activeCanvas_ = IRRender::getActiveCanvasEntityOrNull();
        auto activeIt = canvasToPool_.find(activeCanvas_);
        activePool_ = activeIt != canvasToPool_.end() ? activeIt->second : nullptr;
        staticTag_ = IREntity::getEntityManager().findComponentType<C_Static>();

        // Size + clear the per-worker accumulators (workerCount() is 0 with no
        // job pool → one main-thread slot, matching workerId() == 0).
        const std::size_t slots = static_cast<std::size_t>(IRJob::workerCount()) + 1u;
        if (pendingByWorker_.size() < slots) {
            pendingByWorker_.resize(slots);
        }
        for (std::vector<PendingRange> &worker : pendingByWorker_) {
            worker.clear();
        }

        // Mirrors the cull gate in system_rebuild_grid_voxels.hpp — same
        // shadow-feeder-expanded viewport so off-screen casters whose position
        // update is required for shadow projection still upload. getCullViewport()
        // holds last render frame's snapshot when called from the UPDATE pipeline.
        const IRRender::CullViewportState &cull = IRRender::getCullViewport();
        cullValid_ = cull.canvasSize_.x > 0 && cull.canvasSize_.y > 0;
        if (cullValid_) {
            viewport_ = IRPrefab::SunShadow::shadowFeederCullViewport(
                IRRender::kCullChunkMargin,
                IRPrefab::SunShadow::frameShadowFeederParams(),
                cull
            );
        }
    }

    void tick(
        const Archetype &type,
        std::vector<IREntity::EntityId> &entities,
        std::vector<C_VoxelSetNew> &voxelSets,
        const std::vector<C_WorldTransform> &worldTransforms
    ) {
        // The archetype excludes C_Settled, so a node carrying C_Static
        // holds settling rows only.
        const bool settling = staticTag_ != IREntity::kNullComponent && type.contains(staticTag_);
        const int rowCount = static_cast<int>(entities.size());
        const auto rows = [&](int rowBegin, int rowEnd) {
            if (settling) {
                for (int i = rowBegin; i < rowEnd; ++i) {
                    tickSettlingRow(entities[i], voxelSets[i], worldTransforms[i]);
                }
            } else {
                tickDynamicRange(
                    rowBegin,
                    rowEnd,
                    entities.data(),
                    voxelSets.data(),
                    worldTransforms.data()
                );
            }
        };
        if (rowCount > kGrainSize && IRJob::workerCount() > 0 && IRJob::isMainThread()) {
            IRJob::parallelFor(0, rowCount, kGrainSize, rows);
        } else {
            rows(0, rowCount);
        }
    }

    // A dynamic entity's set: frozen while hidden or LOD-culled, and skipped
    // while none of its pool chunks are in the shadow-feeder cull viewport.
    void tickDynamicRow(
        IREntity::EntityId entityId, C_VoxelSetNew &voxelSet, const C_WorldTransform &worldTransform
    ) {
        tickDynamicRange(0, 1, &entityId, &voxelSet, &worldTransform);
    }

    void tickDynamicRange(
        int rowBegin,
        int rowEnd,
        IREntity::EntityId *entities,
        C_VoxelSetNew *voxelSets,
        const C_WorldTransform *worldTransforms
    ) {
        std::vector<PendingRange> &pending =
            pendingByWorker_[static_cast<std::size_t>(IRJob::workerId())];
        PendingRange openRange;
        IREntity::EntityId cachedCanvas = IREntity::kNullEntity;
        bool hasCachedCanvas = false;
        PoolArrays arrays;
        std::size_t cachedCullChunk = 0;
        bool cachedChunkVisible = false;
        bool hasCachedCullChunk = false;

        for (int i = rowBegin; i < rowEnd; ++i) {
            C_VoxelSetNew &voxelSet = voxelSets[i];
            if (!voxelSet.renders() || voxelSet.numVoxels_ <= 0) {
                continue;
            }

            const IREntity::EntityId canvas = voxelSet.canvasEntity_ == IREntity::kNullEntity
                                                  ? activeCanvas_
                                                  : voxelSet.canvasEntity_;
            if (!hasCachedCanvas || canvas != cachedCanvas) {
                cachedCanvas = canvas;
                hasCachedCanvas = true;
                arrays = poolArrays(poolFor(voxelSet));
                hasCachedCullChunk = false;
            }
            if (arrays.pool_ == nullptr) {
                continue;
            }

            const C_WorldTransform &worldTransform = worldTransforms[i];
            if (cullValid_ && !dynamicRowVisible(
                                  voxelSet,
                                  worldTransform,
                                  arrays,
                                  cachedCullChunk,
                                  cachedChunkVisible,
                                  hasCachedCullChunk
                              )) {
                continue;
            }
            writeRowCached(entities[i], voxelSet, worldTransform, arrays, pending, openRange);
        }
        if (openRange.count_ > 0) {
            appendPendingRange(pending, openRange);
        }
    }

    // A settling static entity's set: no later dispatch makes up for a
    // skipped one, so neither the cull gate nor the `renders()` gate applies
    // and a hidden or culled set is written too. A ghost-held set keeps its
    // ghost positions; the fog evaluator holds the entity while that pose is
    // not its own.
    void tickSettlingRow(
        IREntity::EntityId entityId, C_VoxelSetNew &voxelSet, const C_WorldTransform &worldTransform
    ) {
        if (voxelSet.ghostHeld_ || voxelSet.numVoxels_ <= 0) {
            return;
        }
        C_VoxelPool *poolPtr = poolFor(voxelSet);
        if (poolPtr == nullptr) {
            return;
        }
        writeRow(entityId, voxelSet, worldTransform, *poolPtr);
    }

    // Resolved from the read-only map built on the main thread in beginTick —
    // no EntityManager access from a worker. The active canvas is the
    // dominant case, so take the cached pointer and only hit the map for an
    // explicit canvasEntity_ override.
    C_VoxelPool *poolFor(const C_VoxelSetNew &voxelSet) const {
        const IREntity::EntityId canvas = voxelSet.canvasEntity_;
        if (canvas == IREntity::kNullEntity || canvas == activeCanvas_) {
            return activePool_;
        }
        const auto poolIt = canvasToPool_.find(canvas);
        return poolIt != canvasToPool_.end() ? poolIt->second : nullptr;
    }

    PoolArrays poolArrays(C_VoxelPool *pool) const {
        if (pool == nullptr) {
            return {};
        }
        std::vector<IRRender::VoxelGpuPosition> &globals = pool->getPositionGlobals();
        const std::vector<IRRender::VoxelGpuPosition> &positions = pool->getPositions();
        const std::vector<vec3> &offsets = pool->getPositionOffsets();
        return PoolArrays{
            pool,
            globals.data(),
            globals.size(),
            positions.data(),
            positions.size(),
            offsets.data(),
            offsets.size()
        };
    }

    bool dynamicRowVisible(
        const C_VoxelSetNew &voxelSet,
        const C_WorldTransform &worldTransform,
        const PoolArrays &arrays,
        std::size_t &cachedCullChunk,
        bool &cachedChunkVisible,
        bool &hasCachedCullChunk
    ) const {
        const std::size_t chunkSize = static_cast<std::size_t>(IRRender::kVoxelChunkSize);
        const std::size_t chunk = voxelSet.voxelStartIdx_ / chunkSize;
        const bool allocationFitsChunk =
            voxelSet.allocatedVoxels_ > 0 && static_cast<std::size_t>(voxelSet.allocatedVoxels_) <=
                                                 chunkSize - voxelSet.voxelStartIdx_ % chunkSize;
        bool storedVisible = false;
        if (allocationFitsChunk && hasCachedCullChunk && cachedCullChunk == chunk) {
            storedVisible = cachedChunkVisible;
        } else {
            storedVisible = arrays.pool_->isRangeVisible(
                voxelSet.voxelStartIdx_,
                static_cast<std::size_t>(voxelSet.allocatedVoxels_),
                viewport_
            );
            if (allocationFitsChunk) {
                cachedCullChunk = chunk;
                cachedChunkVisible = storedVisible;
                hasCachedCullChunk = true;
            } else {
                hasCachedCullChunk = false;
            }
        }
        if (storedVisible || voxelSet.voxelStartIdx_ >= arrays.positionCount_) {
            return true;
        }
        const IRComponents::ChunkWorldBounds bounds =
            IRPrefab::Voxel::destinationBounds(voxelSet, *arrays.pool_, worldTransform);
        return arrays.pool_->isWorldBoundsVisible(bounds.worldMin_, bounds.worldMax_, viewport_);
    }

    void writeRow(
        IREntity::EntityId entityId,
        C_VoxelSetNew &voxelSet,
        const C_WorldTransform &worldTransform,
        C_VoxelPool &pool
    ) {
        std::vector<PendingRange> &pending =
            pendingByWorker_[static_cast<std::size_t>(IRJob::workerId())];
        PendingRange openRange;
        writeRowCached(entityId, voxelSet, worldTransform, poolArrays(&pool), pending, openRange);
        if (openRange.count_ > 0) {
            appendPendingRange(pending, openRange);
        }
    }

    void writeRowCached(
        IREntity::EntityId entityId,
        C_VoxelSetNew &voxelSet,
        const C_WorldTransform &worldTransform,
        const PoolArrays &arrays,
        std::vector<PendingRange> &pending,
        PendingRange &openRange
    ) {
        const int writtenCount = IRComponents::detail::updateVoxelSetChildPositions(
            voxelSet.voxelStartIdx_,
            voxelSet.numVoxels_,
            worldTransform.translation_,
            arrays.globals_,
            arrays.globalCount_,
            arrays.positions_,
            arrays.positionCount_,
            arrays.offsets_,
            arrays.offsetCount_
        );
        // A GPU-transform-indirected set has binding 5 written by the
        // UPDATE_VOXEL_POSITIONS_GPU prepass each frame. Its CPU global mirror
        // is still recomputed (a sane translation-only fallback for the
        // STAGE_1 canvas-switch re-seed, and for cull/picking), but it must NOT
        // be queued for the steady-state binding-5 flush — that flush runs after
        // the prepass in the RENDER pipeline and would clobber the GPU positions.
        // Both cases (static + GPU-slotted) defer to endTick via pendingByWorker_,
        // carrying the real written range plus an upload_ flag: the cull caches
        // must follow the rewritten positions in BOTH cases, only the binding-5
        // upload is static-only. This keeps markCullBoundsDirty() on the main
        // thread and off the hot concurrent path (eliminates the same-value
        // concurrent store TSan would flag).
        if (writtenCount > 0) {
            const bool isStatic = voxelSet.gpuTransformSlot_ == IRRender::kVoxelTransformStatic;
            const PendingRange next{
                arrays.pool_,
                voxelSet.voxelStartIdx_,
                static_cast<std::size_t>(writtenCount),
                isStatic
            };
            if (openRange.count_ > 0 &&
                (openRange.pool_ != next.pool_ || openRange.upload_ != next.upload_ ||
                 openRange.startIdx_ + openRange.count_ != next.startIdx_)) {
                appendPendingRange(pending, openRange);
                openRange = {};
            }
            if (openRange.count_ == 0) {
                openRange = next;
            } else {
                openRange.count_ += next.count_;
            }
        }
        if (voxelSet.ownerEntityId_ == IREntity::kNullEntity && entityId != IREntity::kNullEntity &&
            voxelSet.numVoxels_ > 0) {
            // Disjoint per-set span fill + idempotent dirty bool — benign
            // under concurrency (each set owns [voxelStartIdx_, +allocatedVoxels_)).
            IRPrefab::Voxel::adoptOwner(voxelSet, entityId, *arrays.pool_);
        }
    }

    void endTick() {
        // Main-thread merge. Every staged entry invalidates the cull caches over
        // the range it actually rewrote; only a static set additionally queues
        // that range for the binding-5 upload. Invalidation runs here, not in
        // tick, to keep the shared-cache writes off the concurrent path (a
        // TSan concern) — the per-chunk pending bits are bit-packed, so a worker
        // thread writing them would be a genuine race, not a benign same-value
        // store.
        for (std::vector<PendingRange> &worker : pendingByWorker_) {
            for (const PendingRange &range : worker) {
                if (range.upload_) {
                    range.pool_->queuePositionRange(range.startIdx_, range.count_);
                } else {
                    range.pool_->markCullBoundsDirty(range.startIdx_, range.count_);
                }
            }
        }
    }

    static SystemId create() {
        // MainThread: the tick drives IRJob::parallelFor itself, which
        // cannot fan out from a worker, so the system stays out of
        // multi-system groups.
        IRRender::ensureCullViewportSingleton();
        return registerSystem<
            UPDATE_VOXEL_SET_CHILDREN,
            C_VoxelSetNew,
            const C_WorldTransform,
            Exclude<C_Settled>,
            MainThread>("UpdateVoxelSetChildren");
    }
};
} // namespace IRSystem

#endif /* SYSTEM_UPDATE_VOXEL_SET_CHILDREN_H */
