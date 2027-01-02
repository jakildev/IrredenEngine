#ifndef COMPONENT_VOXEL_SET_H
#define COMPONENT_VOXEL_SET_H

#include <irreden/ir_math.hpp>
#include <irreden/ir_constants.hpp>

#include <irreden/common/components/entity_anchor.hpp>
#include <irreden/common/static_notes.hpp>
#include <irreden/render/components/component_voxel.hpp>
#include <irreden/voxel/face_occupancy.hpp>
#include <irreden/voxel/voxel_pool_api.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <utility>
#include <vector>

using namespace IRMath;

namespace IRComponents {

namespace detail {
inline int updateVoxelSetChildPositions(
    std::size_t voxelStartIdx,
    int numVoxels,
    vec3 parentPosition,
    IRRender::VoxelGpuPosition *poolGlobalsOut,
    std::size_t globalCount,
    const IRRender::VoxelGpuPosition *poolPositions,
    std::size_t positionCount,
    const vec3 *poolOffsets,
    std::size_t offsetCount
) {
    const std::size_t writableTail = globalCount > voxelStartIdx ? globalCount - voxelStartIdx : 0u;
    const std::size_t availablePositions =
        positionCount > voxelStartIdx ? positionCount - voxelStartIdx : 0u;
    const std::size_t availableOffsets =
        offsetCount > voxelStartIdx ? offsetCount - voxelStartIdx : 0u;
    const int safeCount = IRMath::min(
        numVoxels,
        static_cast<int>(
            IRMath::min(IRMath::min(availablePositions, availableOffsets), writableTail)
        )
    );
    for (int i = 0; i < safeCount; ++i) {
        const std::size_t slot = voxelStartIdx + static_cast<std::size_t>(i);
        poolGlobalsOut[slot].pos_ = poolPositions[slot].pos_ + poolOffsets[slot] + parentPosition;
    }
    return safeCount;
}

struct VoxelSetColdData {
    const IRRender::VoxelPoolAllocation *arrays_ = nullptr;

    // Headless / pre-canvas staging. Populated by the dense-data ctor
    // when no render canvas is active at construction time (tests,
    // asset-only tooling, prefab spawn before a canvas exists). When
    // present, `numVoxels_` is 0 and the pool spans are empty —
    // the canonical data lives here and `recordCount()` reflects it.
    // `attachToCanvas` moves these into the pool span.
    std::vector<C_Voxel> pendingVoxels_;

    // Origin of `pendingVoxels_` data in voxel-grid space, i.e. the
    // value of `IRAsset::DenseVoxelSet::boundsMin_`. The staged
    // entry at flat index i corresponds to grid position
    // `pendingBoundsMin_ + index1DtoIndex3D(i, size_)`. Outlives the records
    // when a seed fails, so the set still saves the origin it was staged with.
    ivec3 pendingBoundsMin_ = ivec3(0);

    // Authored-source snapshot for the GRID inverse re-voxelize —
    // the CPU analog of the detached path's `C_DetachedRevoxelizeBuffer::
    // sourceGrid_`. While a GRID-mode set rotates, REBUILD_GRID_VOXELS
    // re-arranges the pool span per frame (slot i becomes "dest cell i", and
    // colors are duplicated across slots wherever one source voxel covers
    // several dest cells), so the pool colors stop being the authored truth.
    // This vector holds that truth: captured by the rebuild system on the
    // first non-identity frame (a copy of the span's colors), consumed every
    // rotating frame, and cleared again on the next identity frame after the
    // system restores the span — so its non-emptiness IS the "span is in a
    // re-voxelized arrangement" state, with no separate flag to drift.
    // The color mutators mirror writes into it while it exists so a
    // mutation during a spin survives the per-frame re-derivation. Raw
    // `voxels()` span writes (the SDF-carve pattern) bypass the mirror — they
    // are only valid on a set that has not begun GRID rotation (carve at
    // creation time, before the first rotated frame), same window in which
    // `syncActiveMask()` is honest.
    std::vector<C_Voxel> rotationSourceVoxels_;

    bool holdsNothing() const {
        return pendingVoxels_.empty() && rotationSourceVoxels_.empty() &&
               pendingBoundsMin_ == ivec3(0);
    }
};

// A resident borrows the pool view directly. Only owned blocks carry the
// low bit, so even after canvas teardown destruction never probes the pool.
class VoxelSetStorage {
  public:
    VoxelSetStorage() = default;
    VoxelSetStorage(const VoxelSetStorage &other) {
        if (const auto *data = other.cold()) {
            own(std::make_unique<VoxelSetColdData>(*data));
        } else {
            m_handle = other.m_handle;
        }
    }
    VoxelSetStorage(VoxelSetStorage &&other) noexcept
        : m_handle{std::exchange(other.m_handle, 0)} {}
    VoxelSetStorage &operator=(const VoxelSetStorage &other) {
        return *this = VoxelSetStorage{other};
    }
    VoxelSetStorage &operator=(VoxelSetStorage &&other) noexcept {
        const auto incoming = std::exchange(other.m_handle, 0);
        delete cold();
        m_handle = incoming;
        return *this;
    }
    ~VoxelSetStorage() {
        delete cold();
    }

    VoxelSetColdData *cold() const {
        return (m_handle & kOwned) ? reinterpret_cast<VoxelSetColdData *>(m_handle ^ kOwned)
                                   : nullptr;
    }

    const IRRender::VoxelPoolAllocation *arrays() const {
        return cold() ? cold()->arrays_
                      : reinterpret_cast<const IRRender::VoxelPoolAllocation *>(m_handle);
    }

    void borrow(const IRRender::VoxelPoolAllocation *view) {
        delete cold();
        m_handle = reinterpret_cast<std::uintptr_t>(view);
    }

    void own(std::unique_ptr<VoxelSetColdData> data) {
        delete cold();
        m_handle = reinterpret_cast<std::uintptr_t>(data.release()) | kOwned;
    }

  private:
    static constexpr std::uintptr_t kOwned = 1;
    static_assert(alignof(VoxelSetColdData) >= 2 && alignof(IRRender::VoxelPoolAllocation) >= 2);
    std::uintptr_t m_handle = 0;
};
} // namespace detail

// Allocates a contiguous span of voxels in the canvas VoxelPool.
// Prefer C_ShapeDescriptor for entities whose visual is a geometric shape
// (box, sphere, etc.) -- it avoids per-voxel allocation entirely by
// evaluating SDFs on the GPU. Reserve C_VoxelSetNew for cases that need
// individual voxel colors (imported voxel art, terrain editing, particles).
struct C_VoxelSetNew {
    // Authored record count: the editing, serialization, and local-position
    // domain, and the length of the four accessor views.
    int numVoxels_;

    // Resident pool slots this set owns, starting at `voxelStartIdx_`: equal
    // to `numVoxels_` until REBUILD_GRID_VOXELS grows it, 0 while staged.
    // Slots past `numVoxels_` hold rotated destination output only and stay
    // inactive at identity. Deallocation, active-mask ranges, owner ids, and
    // cull queries cover this count; never edit or serialize the tail.
    int allocatedVoxels_ = 0;

    // Exposed destination cells the last rotated pose needed beyond what the
    // pool could admit. Non-zero means the set is fail-closed: its whole
    // allocation is inactive, its authored records are intact, and
    // REBUILD_GRID_VOXELS retries admission every frame without consulting
    // the cull bounds that the empty allocation can no longer place on screen.
    int unadmittedDestinationCells_ = 0;

    ivec3 size_;

    // Transient render gate. A fog-governed BODY matches
    // C_FogRevealed::shown_ on the active fog canvas and stays open in any
    // other pool, where the owning canvas carries the hide. The pool mask
    // mirrors this gate per voxel.
    bool visible_ = true;

    // Fog keeps this route mirror separate from `visible_`: a held ghost
    // remains active in the pool mask while pose writers still see
    // `renders() == false` and preserve its last shown placement.
    bool ghostHeld_ = false;

    // Second transient render gate, owned by GATE_VOXEL_SETS_BY_LOD: true while
    // the entity's resolved LOD tier is outside [lodMax_ .. lodMin_]. Separate
    // from `visible_` so the two owners never overwrite each other's verdict;
    // the set draws only while `renders()`.
    bool lodCulled_ = false;

    // Routing hint for the mutators below: true once the static-resident
    // transition step has adopted this set for a static owner
    // (`ownerEntityId_`), so a mutation reports itself with
    // `IRPrefab::Static::noteChanged`. Only that step writes it. No system
    // reads it and no work is skipped on it; a stale `true` costs one
    // dropped note.
    bool ownerStatic_ = false;

    // Inclusive LOD band this set draws in, same semantics as
    // C_ShapeDescriptor: lodMin_ is the coarsest tier (largest index), lodMax_
    // the finest (smallest index). The defaults span every tier, so an unmarked
    // set is never gated; co-located sets on disjoint bands swap by zoom.
    // Assigning either field on a settled static entity leaves `lodCulled_`
    // stale until the entity is resettled; `setLodBand` does both.
    IRRender::LodLevel lodMin_ = IRRender::LodLevel::LOD_4;
    IRRender::LodLevel lodMax_ = IRRender::LodLevel::LOD_0;

    // How this set's geometry attaches to the entity's translation.
    // The offset it implies is BAKED into `positions()` at construction, so the
    // rasterize / render / cull / occupancy / picking paths all consume it
    // through those positions and need no anchor branch. It is stored anyway
    // because a baked-and-discarded mode is unobservable: sites that
    // reconstruct the body's center from `size_` (deformation pivots, particle
    // emission) must ask `anchorLocalCenter(anchor_, size_)` instead of
    // assuming a convention, and the serializer needs it to rebuild GROUND's
    // half-integer origin, which an `ivec3` boundsMin cannot represent.
    EntityAnchor anchor_ = EntityAnchor::CORNER;

    IREntity::EntityId canvasEntity_ = IREntity::kNullEntity;
    IREntity::EntityId ownerEntityId_ = IREntity::kNullEntity;

    // Index into the canvas voxel pool's underlying arrays. Captured at
    // allocation time; a pointer-diff against a separately cached
    // @c C_VoxelPool* goes wild once the pool storage moves.
    size_t voxelStartIdx_ = 0;

    // Number of this set's voxels currently carrying a non-zero per-trixel
    // priority. Maintained by changeVoxelPriority / changeVoxelPriorityAll;
    // each change also pushes its delta to the owning pool's aggregate
    // (IRPrefab::VoxelPool::adjustPerTrixelPriorityVoxelCount) so the pool can
    // report — once per frame, no per-voxel scan — whether the finalization shader
    // must decode the entity-id carrier. Released back to the pool in onDestroy().
    std::uint32_t perTrixelPriorityVoxelCount_ = 0;

    // GPU transform-indirection slot for this set. `kVoxelTransformStatic`
    // (the default) keeps the set on the CPU-direct world-position path:
    // UPDATE_VOXEL_SET_CHILDREN folds the parent translation in and uploads
    // binding 5 directly. Any other value routes the set through the GPU
    // voxel-position prepass — its voxels carry this slot as their per-voxel
    // transform index, and UPDATE_VOXEL_POSITIONS_GPU writes
    // EntityTransformBuffer[slot] from the entity's C_WorldTransform each frame.
    std::uint32_t gpuTransformSlot_ = IRRender::kVoxelTransformStatic;

    // Raw pool slices, including during GRID rotation. Growth, detach and
    // pool teardown invalidate a slice. The output-only tail is never exposed.
    std::span<IRRender::VoxelGpuPosition> positions() {
        return slice(&IRRender::VoxelPoolAllocation::positions_);
    }

    std::span<const IRRender::VoxelGpuPosition> positions() const {
        return slice(&IRRender::VoxelPoolAllocation::positions_);
    }

    std::span<vec3> positionOffsets() {
        return slice(&IRRender::VoxelPoolAllocation::positionOffsets_);
    }

    std::span<const vec3> positionOffsets() const {
        return slice(&IRRender::VoxelPoolAllocation::positionOffsets_);
    }

    std::span<IRRender::VoxelGpuPosition> globalPositions() {
        return slice(&IRRender::VoxelPoolAllocation::positionGlobals_);
    }

    std::span<const IRRender::VoxelGpuPosition> globalPositions() const {
        return slice(&IRRender::VoxelPoolAllocation::positionGlobals_);
    }

    std::span<C_Voxel> voxels() {
        return slice(&IRRender::VoxelPoolAllocation::voxels_);
    }

    std::span<const C_Voxel> voxels() const {
        return slice(&IRRender::VoxelPoolAllocation::voxels_);
    }

    // `targetCanvas` selects which canvas's voxel pool this set allocates
    // from. `kNullEntity` (the default) selects the currently-active canvas,
    // normally "main". Pass a detached entity's per-entity canvas to render
    // this set into that canvas.
    C_VoxelSetNew(
        ivec3 size,
        Color color,
        EntityAnchor anchor,
        IREntity::EntityId targetCanvas = IREntity::kNullEntity
    )
        : numVoxels_{size.x * size.y * size.z}
        , size_{size}
        , anchor_{anchor} {
        // The usertype ctor path binds this overload directly and bypasses the
        // schema range-check `prefab_api.cpp` applies to enum-typed prefab
        // fields, so validate here — it covers the C++ and Lua callers alike.
        IR_ASSERT(
            anchor >= EntityAnchor::kFirst && anchor <= EntityAnchor::kLast,
            "C_VoxelSetNew: EntityAnchor out of range"
        );
        const int requestedVoxels = size.x * size.y * size.z;
        canvasEntity_ = targetCanvas != IREntity::kNullEntity
                            ? targetCanvas
                            : IRPrefab::VoxelPool::activeCanvasEntity();
        auto [allocation, arrays] =
            IRPrefab::VoxelPool::allocateForSet(requestedVoxels, canvasEntity_);
        voxelStartIdx_ = allocation.startIndex_;

        // Keep runtime-safe bounds even if allocation returns an unexpected span size.
        numVoxels_ = static_cast<int>(IRMath::min(
            IRMath::min(allocation.positions_.size(), allocation.positionOffsets_.size()),
            IRMath::min(allocation.positionGlobals_.size(), allocation.voxels_.size())
        ));
        if (numVoxels_ != requestedVoxels) {
            IRE_LOG_ERROR(
                "VoxelSet allocation mismatch: requested={}, positions={}, offsets={}, "
                "globals={}, colors={}",
                requestedVoxels,
                allocation.positions_.size(),
                allocation.positionOffsets_.size(),
                allocation.positionGlobals_.size(),
                allocation.voxels_.size()
            );
            // Release whatever the allocator handed back: `numVoxels_` is the
            // min-span count, so a partial span is returned and an
            // out-of-voxels fall-through (no slots reserved, `numVoxels_ == 0`)
            // is a no-op. Zeroing `numVoxels_` keeps `onDestroy()`'s guard
            // correct.
            IRPrefab::VoxelPool::deallocate(
                voxelStartIdx_,
                static_cast<size_t>(numVoxels_),
                canvasEntity_
            );
            numVoxels_ = 0;
            size_ = ivec3(0);
            return;
        }
        // Canvas teardown drops the view by re-staging records, and an empty set
        // has none to re-stage, so a view borrowed here would outlive its pool.
        m_storage.borrow(numVoxels_ > 0 ? arrays : nullptr);
        allocatedVoxels_ = numVoxels_;

        const vec3 offset = anchorOffset(anchor, size);
        const auto local = positions();
        const auto records = voxels();
        for (int x = 0; x < size.x; x++) {
            for (int y = 0; y < size.y; y++) {
                for (int z = 0; z < size.z; z++) {
                    const int idx = index3DtoIndex1D(ivec3(x, y, z), size);
                    local[idx] = IRRender::VoxelGpuPosition{vec3(x, y, z) + offset, 0.0f};
                    records[idx].color_ = color;
                }
            }
        }
        // Default `color` is opaque (alpha=255 from `IRMath::Color`'s ctor),
        // so the fast-path is `markRangeActive`. The fallback handles a caller
        // who passes a transparent color.
        if (color.alpha_ != 0) {
            IRPrefab::VoxelPool::markRangeActive(voxelStartIdx_, numVoxels_, canvasEntity_);
        } else {
            IRPrefab::VoxelPool::markRangeInactive(voxelStartIdx_, numVoxels_, canvasEntity_);
        }
        IRPrefab::Voxel::recomputeFaceOccupancy(records, size_);
        IRE_LOG_DEBUG("Allocated {} voxel(s)", numVoxels_);
    }

    // `bool` spelling of the CORNER / CENTER anchors. A separate overload
    // rather than a defaulted `EntityAnchor` parameter so
    // `C_VoxelSetNew(size, color)` stays unambiguous — which is why the
    // `EntityAnchor` overload deliberately does NOT default its anchor.
    C_VoxelSetNew(
        ivec3 size,
        Color color = IRColors::kGreen,
        bool centerAroundOrigin = false,
        IREntity::EntityId targetCanvas = IREntity::kNullEntity
    )
        : C_VoxelSetNew(
              size,
              color,
              centerAroundOrigin ? EntityAnchor::CENTER : EntityAnchor::CORNER,
              targetCanvas
          ) {}

    C_VoxelSetNew(int width, int height, int depth)
        : C_VoxelSetNew(ivec3(width, height, depth)) {}

    C_VoxelSetNew(int width, int height, int depth, Color color)
        : C_VoxelSetNew(ivec3(width, height, depth), color) {}

    // Headless-safe, zero pool interaction. Produces an empty placeholder set
    // (numVoxels_ == 0, no canvas captured). It must NOT
    // allocate: the world-snapshot loader default-constructs a C_VoxelSetNew
    // inside `Result<C_VoxelSetNew>` while decoding (including the mutation-free
    // validate pass), so a pool-touching default ctor would both break the
    // "zero world mutation on error" contract and assert headlessly (no render
    // manager). The allocating element-count ctor is `C_VoxelSetNew(ivec3)`.
    C_VoxelSetNew()
        : numVoxels_{0}
        , size_{ivec3(0, 0, 0)} {}

    // Tag selecting the zero-pool staged constructor.
    struct StagedInit {};

    // Construct directly in staged mode with NO pool interaction. The load
    // path (`SaveSerialize<C_VoxelSetNew>::read`) uses this so deserialization
    // — including the loader's mutation-free validate pass
    // (`world_snapshot.cpp` dry-runs `read`) — never allocates
    // a pool span. `attachToCanvas` moves the staged data into a live span once
    // a render context exists. The GPU transform slot is not
    // persisted; a reloaded non-static set re-registers a fresh slot lazily.
    C_VoxelSetNew(
        StagedInit,
        ivec3 size,
        ivec3 boundsMin,
        std::vector<C_Voxel> voxels,
        IREntity::EntityId canvasEntity,
        EntityAnchor anchor = EntityAnchor::CORNER
    )
        : numVoxels_{0}
        , size_{size}
        , anchor_{anchor}
        , canvasEntity_{canvasEntity} {
        stage(boundsMin, std::move(voxels));
    }

    // Dense-data ctor for Prefab.spawn — headless-safe: stages in
    // `pendingVoxels()` without a canvas, allocates from the pool with one.
    // Bounds + ordering semantics live in `voxel/CLAUDE.md` "C_VoxelSetNew
    // headless / staged mode" and `voxel/dense_bridge.hpp`.
    C_VoxelSetNew(
        ivec3 boundsMin,
        ivec3 boundsMax,
        std::span<const C_Voxel> voxels,
        EntityAnchor anchor = EntityAnchor::CORNER,
        IREntity::EntityId targetCanvas = IREntity::kNullEntity
    )
        : numVoxels_{0}
        , size_{boundsMax - boundsMin}
        , anchor_{anchor} {
        IR_ASSERT(
            anchor >= EntityAnchor::kFirst && anchor <= EntityAnchor::kLast,
            "C_VoxelSetNew: EntityAnchor out of range"
        );
        canvasEntity_ = targetCanvas != IREntity::kNullEntity
                            ? targetCanvas
                            : IRPrefab::VoxelPool::activeCanvasEntityOrNull();
        const ivec3 extent = size_;
        const std::size_t requestedVoxels = (extent.x > 0 && extent.y > 0 && extent.z > 0)
                                                ? static_cast<std::size_t>(extent.x) *
                                                      static_cast<std::size_t>(extent.y) *
                                                      static_cast<std::size_t>(extent.z)
                                                : 0u;
        if (requestedVoxels == 0u || voxels.size() != requestedVoxels) {
            // Empty or mismatched payload — leave the set empty and let
            // the caller diagnose via `recordCount()`. Avoids allocating
            // pool slots we can't faithfully populate.
            size_ = ivec3(0);
            return;
        }

        if (canvasEntity_ == IREntity::kNullEntity) {
            // Headless / pre-canvas staging path.
            stage(boundsMin, std::vector<C_Voxel>(voxels.begin(), voxels.end()));
            return;
        }

        // Preserve the asset's authored origin for CORNER; semantic anchors
        // intentionally recenter the dense extent like the allocating ctor.
        const vec3 origin =
            anchor == EntityAnchor::CORNER ? vec3(boundsMin) : anchorOffset(anchor, size_);
        seedIntoPool(origin, voxels, canvasEntity_);
        IRE_LOG_DEBUG("Allocated {} dense voxel(s) from voxel_ref", numVoxels_);
    }

    // Records of a staged set, empty once it is pool-resident. The span edits
    // records in place; it cannot grow a set that has none.
    std::span<C_Voxel> pendingVoxels() {
        return m_storage.cold() ? std::span<C_Voxel>{m_storage.cold()->pendingVoxels_}
                                : std::span<C_Voxel>{};
    }

    std::span<const C_Voxel> pendingVoxels() const {
        return m_storage.cold() ? std::span<const C_Voxel>{m_storage.cold()->pendingVoxels_}
                                : std::span<const C_Voxel>{};
    }

    // Grid-space origin the set was staged with, zero for a set built into a
    // pool. `localOriginMin()` is the origin of a set in either state.
    ivec3 pendingBoundsMin() const {
        return m_storage.cold() ? m_storage.cold()->pendingBoundsMin_ : ivec3(0);
    }

    // Authored records of a set whose span REBUILD_GRID_VOXELS has rearranged;
    // empty while the span itself is authored. Take the span once before a
    // per-voxel loop.
    std::span<C_Voxel> rotationSourceVoxels() {
        return m_storage.cold() ? std::span<C_Voxel>{m_storage.cold()->rotationSourceVoxels_}
                                : std::span<C_Voxel>{};
    }

    std::span<const C_Voxel> rotationSourceVoxels() const {
        return m_storage.cold() ? std::span<const C_Voxel>{m_storage.cold()->rotationSourceVoxels_}
                                : std::span<const C_Voxel>{};
    }

    // Snapshot @p records as the authored source of a GRID rotation. An empty
    // @p records clears the snapshot.
    void captureRotationSource(std::span<const C_Voxel> records) {
        if (records.empty()) {
            clearRotationSource();
            return;
        }
        std::vector<C_Voxel> snapshot(records.begin(), records.end());
        if (!m_storage.cold()) {
            auto data = std::make_unique<detail::VoxelSetColdData>();
            data->arrays_ = m_storage.arrays();
            m_storage.own(std::move(data));
        }
        m_storage.cold()->rotationSourceVoxels_ = std::move(snapshot);
    }

    void clearRotationSource() {
        if (!m_storage.cold()) {
            return;
        }
        m_storage.cold()->rotationSourceVoxels_ = {};
        releaseColdBlockIfUnused();
    }

    // Diagnostic for tests of the block's lifetime, which the accessors above
    // cannot tell from an emptied one. Never branch on it.
    bool ownsColdBlock() const {
        return m_storage.cold() != nullptr;
    }

    std::size_t recordCount() const {
        const std::size_t staged = pendingVoxels().size();
        return staged == 0 ? static_cast<std::size_t>(numVoxels_) : staged;
    }

    void onDestroy() {
        // `numVoxels_ > 0` iff a pool allocation succeeded and was fully
        // populated. Both ctors' mismatch paths deallocate the reservation
        // inline and zero `numVoxels_`, and the headless staging path
        // never touches the pool — so this guard skips exactly the cases
        // that have nothing to release.
        if (numVoxels_ > 0) {
            // Release this set's per-trixel-priority contribution before
            // the span goes back to the pool, so a canvas whose only priority
            // voxels lived in a destroyed set drops back to the fast path.
            if (perTrixelPriorityVoxelCount_ > 0) {
                IRPrefab::VoxelPool::adjustPerTrixelPriorityVoxelCount(
                    -static_cast<int>(perTrixelPriorityVoxelCount_),
                    canvasEntity_
                );
                perTrixelPriorityVoxelCount_ = 0;
            }
            IRPrefab::VoxelPool::deallocate(
                voxelStartIdx_,
                static_cast<size_t>(allocatedVoxels_),
                canvasEntity_
            );
            IRE_LOG_DEBUG("Deallocated {} voxels", allocatedVoxels_);
        }
    }

    // Move this resident set to a fresh span of @p capacity slots in @p pool,
    // its own pool. Transactional: the replacement is allocated and fully
    // seeded before the old span is freed, and nothing changes when the pool
    // cannot admit the request (returns false). The first `numVoxels_` slots
    // take the authored records — `rotationSourceVoxels()` while a GRID pose
    // is active, never the derived destination arrangement — with their
    // local positions, offsets, globals, and per-voxel transform indices; the
    // tail starts inactive. Owner id, GPU transform slot, fog carrier policy,
    // and the active mask are re-applied over the whole new span, and its
    // positions are queued for upload.
    bool growAllocation(C_VoxelPool &pool, int capacity) {
        if (numVoxels_ <= 0 || capacity <= allocatedVoxels_ ||
            !pool.canAllocateVoxels(static_cast<unsigned int>(capacity))) {
            return false;
        }
        const std::size_t oldStart = voxelStartIdx_;
        const std::size_t oldCount = static_cast<std::size_t>(allocatedVoxels_);
        const std::size_t authored = static_cast<std::size_t>(numVoxels_);
        const std::size_t count = static_cast<std::size_t>(capacity);
        const IRRender::VoxelPoolAllocation allocation =
            pool.allocateVoxels(static_cast<unsigned int>(capacity));
        if (allocation.voxels_.size() != count) {
            pool.deallocateVoxels(allocation.startIndex_, allocation.voxels_.size());
            return false;
        }
        const std::size_t newStart = allocation.startIndex_;

        std::vector<IRRender::VoxelGpuPosition> &positions = pool.getPositions();
        std::vector<vec3> &offsets = pool.getPositionOffsets();
        std::vector<IRRender::VoxelGpuPosition> &globals = pool.getPositionGlobals();
        std::vector<C_Voxel> &colors = pool.getColors();
        const std::span<const C_Voxel> rotationSource = rotationSourceVoxels();
        const bool rotated = rotationSource.size() == authored;
        for (std::size_t i = 0; i < authored; ++i) {
            positions[newStart + i] = positions[oldStart + i];
            offsets[newStart + i] = offsets[oldStart + i];
            globals[newStart + i] = globals[oldStart + i];
            colors[newStart + i] = rotated ? rotationSource[i] : colors[oldStart + i];
        }
        for (std::size_t i = authored; i < count; ++i) {
            positions[newStart + i] = IRRender::VoxelGpuPosition{vec3(0.0f), 0.0f};
            offsets[newStart + i] = vec3(0.0f);
            globals[newStart + i] = IRRender::VoxelGpuPosition{vec3(0.0f), 0.0f};
            colors[newStart + i] = C_Voxel{Color{0, 0, 0, 0}};
        }
        pool.applyFogCarrierPolicy(std::span<C_Voxel>{colors.data() + newStart, count});

        const std::vector<std::uint32_t> &transformIndices = pool.getTransformIndices();
        const bool perVoxelTransforms = std::any_of(
            transformIndices.begin() + static_cast<std::ptrdiff_t>(oldStart),
            transformIndices.begin() + static_cast<std::ptrdiff_t>(oldStart + authored),
            [](std::uint32_t index) { return index != IRRender::kVoxelTransformStatic; }
        );
        if (perVoxelTransforms) {
            pool.setTransformIndicesForRange(
                newStart,
                std::span<const std::uint32_t>{transformIndices.data() + oldStart, authored}
            );
        }
        if (gpuTransformSlot_ != IRRender::kVoxelTransformStatic) {
            pool.setTransformIndexForRange(
                newStart + authored,
                count - authored,
                gpuTransformSlot_
            );
        }
        if (ownerEntityId_ != IREntity::kNullEntity) {
            pool.setEntityIdForRange(newStart, count, ownerEntityId_);
        }
        if (masksActive()) {
            pool.resyncActiveMaskFromColors(newStart, count);
        } else {
            pool.clearActiveMaskRange(newStart, count);
        }
        pool.queuePositionRange(newStart, count);
        pool.markRecordsChanged(newStart, count);

        pool.deallocateVoxels(oldStart, oldCount);

        voxelStartIdx_ = newStart;
        allocatedVoxels_ = capacity;
        return true;
    }

    // True while neither render gate hides the set. Every site that writes the
    // pool active mask or does per-frame work for a drawn set asks this, never
    // `visible_` alone.
    bool renders() const {
        return visible_ && !lodCulled_;
    }

    bool masksActive() const {
        return (visible_ || ghostHeld_) && !lodCulled_;
    }

    // Flip the LOD gate and bring the pool mask in line with it. A culled set
    // keeps its span, colors and authored alpha exactly as a hidden one does,
    // so the flip is reversible and allocation-free. A staged set has no span;
    // the seed honours the gate when it lands.
    void setLodCulled(bool culled) {
        if (culled == lodCulled_) {
            return;
        }
        lodCulled_ = culled;
        if (numVoxels_ <= 0) {
            return;
        }
        if (masksActive()) {
            IRPrefab::VoxelPool::resyncRangeFromColors(
                voxelStartIdx_,
                allocatedVoxels_,
                canvasEntity_
            );
        } else {
            IRPrefab::VoxelPool::markRangeInactive(voxelStartIdx_, allocatedVoxels_, canvasEntity_);
        }
    }

    // Change the LOD band this set draws in. `GATE_VOXEL_SETS_BY_LOD`
    // re-derives `lodCulled_` from it on its next pass.
    void setLodBand(IRRender::LodLevel lodMin, IRRender::LodLevel lodMax) {
        lodMin_ = lodMin;
        lodMax_ = lodMax;
        noteOwnerChanged();
    }

    // Every record mutator notifies, including hidden sets: visibility gates
    // active-mask writes, but bounds derive from authored alpha, the GPU
    // record buffer receives only notified ranges, and a cached copy of the
    // records (a re-voxelize seed) keys on the pool's content generation. A
    // skipped notification can leave a shown set rejected by stale off-screen
    // bounds, drawing its old records, or a hosted part drawing its old voxels.
    void markPoolRecordsChanged() {
        markPoolRecordsChanged(0, numVoxels_);
    }

    void markPoolRecordsChanged(int first, int count) {
        if (count <= 0) {
            return;
        }
        IRPrefab::VoxelPool::withPoolByEntity(canvasEntity_, [&](C_VoxelPool &pool) {
            const std::size_t start = voxelStartIdx_ + static_cast<std::size_t>(first);
            pool.markCullBoundsDirty(start, static_cast<std::size_t>(count));
            pool.markRecordsChanged(start, static_cast<std::size_t>(count));
        });
        noteOwnerChanged();
    }

    // Mirror one slot's record into the rotation-source snapshot, if it
    // exists, so a mutation made during a GRID spin survives the per-frame
    // re-voxelize.
    void mirrorToRotationSource(int idx) {
        const std::span<C_Voxel> rotationSource = rotationSourceVoxels();
        if (static_cast<std::size_t>(idx) < rotationSource.size()) {
            rotationSource[idx] = voxels()[idx];
        }
    }

    // Whole-set form, for a mutator that wrote every record.
    void mirrorAllToRotationSource() {
        const std::span<const C_Voxel> records = voxels();
        const std::span<C_Voxel> rotationSource = rotationSourceVoxels();
        std::copy_n(
            records.begin(),
            IRMath::min(records.size(), rotationSource.size()),
            rotationSource.begin()
        );
    }

    void changeVoxelColor(ivec3 index, Color color) {
        const int idx = index3DtoIndex1D(index, size_);
        voxels()[idx].color_ = color;
        mirrorToRotationSource(idx);
        markPoolRecordsChanged(idx, 1);
        if (masksActive()) {
            IRPrefab::VoxelPool::markVoxelActive(
                voxelStartIdx_,
                idx,
                color.alpha_ != 0,
                canvasEntity_
            );
        }
    }

    void changeVoxelColorAll(Color color) {
        for (C_Voxel &voxel : voxels()) {
            voxel.color_ = color;
        }
        mirrorAllToRotationSource();
        markPoolRecordsChanged();
        if (!masksActive()) {
            return;
        }
        if (color.alpha_ != 0) {
            IRPrefab::VoxelPool::markRangeActive(voxelStartIdx_, numVoxels_, canvasEntity_);
        } else {
            IRPrefab::VoxelPool::markRangeInactive(voxelStartIdx_, numVoxels_, canvasEntity_);
        }
    }

    // Per-trixel render priority. Sets the low 2 bits of the voxel's
    // `reserved_` carrier — 0 = default world tier, higher = renders in front of
    // lower tiers regardless of depth. Rides the queued Voxel-record (binding 6)
    // upload, so no active-mask change is needed; the stage-2 raster packs it into
    // the entity-id carrier and f_trixel_to_framebuffer resolves
    // tier = max(perEntityTier, perTrixelTier). Default 0 ⇒ byte-identical.
    void changeVoxelPriority(ivec3 index, std::uint8_t priority) {
        const int idx = index3DtoIndex1D(index, size_);
        const bool wasSet = (voxels()[idx].reserved_ & 0x3u) != 0u;
        voxels()[idx].reserved_ = (voxels()[idx].reserved_ & ~0x3u) | (priority & 0x3u);
        const bool nowSet = (priority & 0x3u) != 0u;
        if (nowSet != wasSet) {
            const int delta = nowSet ? 1 : -1;
            perTrixelPriorityVoxelCount_ =
                static_cast<std::uint32_t>(static_cast<int>(perTrixelPriorityVoxelCount_) + delta);
            IRPrefab::VoxelPool::adjustPerTrixelPriorityVoxelCount(delta, canvasEntity_);
        }
        mirrorToRotationSource(idx);
        // Priority is not a cull-bounds input; only the record range is notified.
        notifyRecordsChanged(idx, 1);
    }

    void changeVoxelPriorityAll(std::uint8_t priority) {
        for (C_Voxel &voxel : voxels()) {
            voxel.reserved_ = (voxel.reserved_ & ~0x3u) | (priority & 0x3u);
        }
        mirrorAllToRotationSource();
        // Conservative-TRUE: counts every slot (active or not) — an inactive
        // priority voxel can't render, so an over-count only costs the fast path.
        const std::uint32_t newCount =
            (priority & 0x3u) != 0u ? static_cast<std::uint32_t>(numVoxels_) : 0u;
        const int delta =
            static_cast<int>(newCount) - static_cast<int>(perTrixelPriorityVoxelCount_);
        IRPrefab::VoxelPool::adjustPerTrixelPriorityVoxelCount(delta, canvasEntity_);
        perTrixelPriorityVoxelCount_ = newCount;
        notifyRecordsChanged(0, numVoxels_);
    }

    void deactivateAll() {
        for (C_Voxel &voxel : voxels()) {
            voxel.deactivate();
        }
        mirrorAllToRotationSource();
        markPoolRecordsChanged();
        IRPrefab::VoxelPool::markRangeInactive(voxelStartIdx_, numVoxels_, canvasEntity_);
        IRPrefab::Voxel::recomputeFaceOccupancy(voxels(), size_);
    }

    void activateAll() {
        for (C_Voxel &voxel : voxels()) {
            voxel.activate();
        }
        mirrorAllToRotationSource();
        markPoolRecordsChanged();
        if (masksActive()) {
            IRPrefab::VoxelPool::markRangeActive(voxelStartIdx_, numVoxels_, canvasEntity_);
        }
        IRPrefab::Voxel::recomputeFaceOccupancy(voxels(), size_);
    }

    // Activates all voxels in the plane perpendicular to `axis` at `planeIndex`
    // and sets their color. Pair with deactivateAll() to seed an editor scene.
    // axis: 0=X, 1=Y, 2=Z. planeIndex must be in [0, size_[axis]).
    void fillPlane(int axis, int planeIndex, Color color) {
        const ivec3 sz = size_;
        auto [dim0, dim1] = IRMath::perpendicularAxes(axis);
        const auto records = voxels();
        IRPrefab::VoxelPool::withPoolByEntity(canvasEntity_, [&](IRComponents::C_VoxelPool &pool) {
            for (int a = 0; a < sz[dim0]; ++a) {
                for (int b = 0; b < sz[dim1]; ++b) {
                    ivec3 coord{0, 0, 0};
                    coord[axis] = planeIndex;
                    coord[dim0] = a;
                    coord[dim1] = b;
                    const int idx = IRMath::index3DtoIndex1D(coord, sz);
                    records[idx].color_ = color;
                    records[idx].activate();
                    mirrorToRotationSource(idx);
                    if (masksActive()) {
                        pool.setActiveBit(voxelStartIdx_ + idx);
                    }
                }
            }
        });
        markPoolRecordsChanged();
        IRPrefab::Voxel::recomputeFaceOccupancy(records, sz);
    }

    void reshape(Shape3D shape3D) {
        const auto records = voxels();
        if (shape3D == Shape3D::RECTANGULAR_PRISM) {
            for (C_Voxel &voxel : records) {
                voxel.activate();
            }
            mirrorAllToRotationSource();
            if (masksActive()) {
                IRPrefab::VoxelPool::markRangeActive(voxelStartIdx_, numVoxels_, canvasEntity_);
            }
        }
        if (shape3D == Shape3D::SPHERE) {
            vec3 center = vec3(size_) / 2.0f;
            float radius = min(size_.x, min(size_.y, size_.z)) / 2.0f;
            for (int x = 0; x < size_.x; x++) {
                for (int y = 0; y < size_.y; y++) {
                    for (int z = 0; z < size_.z; z++) {
                        vec3 pos = vec3(x, y, z);
                        float distance = length(pos - center);
                        int index = index3DtoIndex1D(ivec3(x, y, z), size_);
                        if (distance >= radius) {
                            records[index].deactivate();
                        } else {
                            records[index].activate();
                        }
                    }
                }
            }
            mirrorAllToRotationSource();
            // Sphere splits the span into active interior + inactive
            // exterior — resync from per-voxel alpha rather than picking
            // bulk active/inactive.
            if (masksActive()) {
                IRPrefab::VoxelPool::resyncRangeFromColors(
                    voxelStartIdx_,
                    numVoxels_,
                    canvasEntity_
                );
            }
        }
        markPoolRecordsChanged();
        IRPrefab::Voxel::recomputeFaceOccupancy(records, size_);
    }

    // ---- Encapsulated raw-edit API ------------------------------
    // Supported entry points for custom carves/edits the bulk mutators
    // don't cover. Each restores every derived invariant this set maintains
    // (rotation-source mirror -> pool active-mask -> face occupancy) once at
    // the end, so callers must NOT hand-roll syncActiveMask() /
    // recomputeFaceOccupancy() — dropping the recompute renders a carved set
    // black under the lit/rotated path.

    // Apply `fn(index, voxel, localPos)` to every voxel, then resync once.
    // `localPos` is the voxel's local coordinate (`positions()[i].pos_`), so
    // SDF / surface / bone carves can classify by position.
    template <typename Fn> void editVoxels(Fn &&fn) {
        const auto records = voxels();
        const auto local = positions();
        for (int i = 0; i < numVoxels_; ++i) {
            fn(i, records[i], local[i].pos_);
        }
        resyncDerivedState();
    }

    // Sugar over editVoxels for the common "deactivate voxels failing a
    // predicate" carve. `shouldDeactivate(localPos)` returns true to clear.
    template <typename Fn> void carve(Fn &&shouldDeactivate) {
        editVoxels([&](int, C_Voxel &voxel, vec3 localPos) {
            if (shouldDeactivate(localPos)) {
                voxel.deactivate();
            }
        });
    }

    // Escape hatch for a multi-pass edit that writes the raw `voxels()` span
    // across several loops: do all the raw writes, then call this once.
    void resyncAfterRawEdits() {
        resyncDerivedState();
    }

    // Returns the number of positions actually written (safeCount), or 0 if
    // the pool-bounds guard fires (numVoxels_ exceeds available pool slots).
    // The caller gates visibility — call only when the set is within the
    // shadow-feeder cull viewport — and queues exactly the returned range for
    // GPU upload, so stale tail slots are never queued on a bounds-guard
    // overflow.
    int updateAsChild(
        vec3 parentPosition,
        std::vector<IRRender::VoxelGpuPosition> &poolGlobalsOut,
        const std::vector<IRRender::VoxelGpuPosition> &poolPositions,
        const std::vector<vec3> &poolOffsets
    ) {
        return detail::updateVoxelSetChildPositions(
            voxelStartIdx_,
            numVoxels_,
            parentPosition,
            poolGlobalsOut.data(),
            poolGlobalsOut.size(),
            poolPositions.data(),
            poolPositions.size(),
            poolOffsets.data(),
            poolOffsets.size()
        );
    }

    // Re-derive the pool's per-slot active mask from this set's color
    // alphas while the set renders. Hidden or LOD-culled sets retain their authored
    // colors while their mask stays clear until their visibility owner shows
    // them. Required after any raw `voxels()` alpha write
    // (`voxels()[i].activate()`, `voxels()[i].deactivate()`, or
    // `voxels()[i].color_ = ...` with a different alpha) that bypasses the
    // mutator methods: without it the visibility-compact shader emits the
    // deactivated slots (mask still set from the ctor) and stage 2 overwrites
    // surface pixels with the transparent inactive ones at the same iso depth.
    //
    // Prefer `editVoxels` / `carve` / `resyncAfterRawEdits` for custom edits
    // — they run this AND the face-occupancy recompute together. This is the
    // low-level pool primitive underneath them; a direct caller owns the
    // matching `recomputeFaceOccupancy` call itself.
    void syncActiveMask() {
        if (numVoxels_ <= 0) {
            return;
        }
        // Hidden raw alpha edits still invalidate derived cull bounds.
        markPoolRecordsChanged();
        if (!masksActive()) {
            return;
        }
        IRPrefab::VoxelPool::resyncRangeFromColors(
            voxelStartIdx_,
            static_cast<std::size_t>(numVoxels_),
            canvasEntity_
        );
    }

    // Canvas-attach / post-load seed pass. Moves a
    // *staged* set (headless-constructed, or freshly deserialized by
    // SaveSerialize<C_VoxelSetNew>) into a live pool span so it renders.
    // No-op unless the set is staged (`pendingVoxels()` non-empty and
    // `numVoxels_ == 0`) — that honest state, not a dirty flag, gates the
    // one-shot: a seeded set fails the gate, so a per-frame driver that
    // calls this is self-terminating.
    // Target canvas resolves in priority order: explicit @p canvas > the set's
    // saved `canvasEntity_` (an id-stable C_Persistent canvas survives
    // `resetGameplay`) > the active canvas. Queues the seeded range for GPU
    // position upload; the seed queues records + active-mask itself, and
    // lighting/AO/shadow/fog textures re-derive from the
    // re-seeded pool on the next render tick. Stays staged (returns false
    // without seeding) if no live pool can be resolved; true means the set is
    // now pool-resident, which is the driver's cue for the per-entity
    // follow-up (`SEED_STAGED_VOXELS` re-stamps a rigged set's bone slots).
    bool attachToCanvas(IREntity::EntityId canvas = IREntity::kNullEntity) {
        if (numVoxels_ > 0 || pendingVoxels().empty()) {
            return false;
        }
        IREntity::EntityId target = canvas != IREntity::kNullEntity ? canvas : canvasEntity_;
        if (!IRPrefab::VoxelPool::hasPool(target)) {
            target = IRPrefab::VoxelPool::activeCanvasEntityOrNull();
        }
        if (!IRPrefab::VoxelPool::hasPool(target)) {
            return false; // no live pool to seed into — leave the set staged
        }
        // Move the records out before seeding, so the "is this set staged" gate
        // stays honest. Do NOT try to keep an exhausted seed retryable by
        // leaving the records in place: on a pool-allocation mismatch
        // seedIntoPool zeroes *both* numVoxels_ and
        // size_, so a later-frame retry would read extent == (0,0,0), seed zero
        // voxels into a correctly-sized allocation, and leave the set resident
        // over uninitialized slots — a silent render of garbage. A mismatch here
        // means genuine pool exhaustion (already IRE_LOG_ERROR'd), and a world
        // load frees no pool space between frames, so the retry never recovers
        // anyway — it only churns SEED_STAGED_VOXELS every frame. Drop the set
        // to a clean non-resident no-render instead; a clean no-render beats a
        // corrupt render. Only the staged origin survives a failed seed, because
        // `localOriginMin()` still reports it to a save.
        const std::vector<C_Voxel> staged = std::exchange(m_storage.cold()->pendingVoxels_, {});
        seedIntoPool(stagedOrigin(), staged, target);
        if (numVoxels_ <= 0) {
            releaseColdBlockIfUnused();
            return false;
        }
        IRPrefab::VoxelPool::queuePositionRange(
            voxelStartIdx_,
            static_cast<std::size_t>(numVoxels_),
            canvasEntity_
        );
        return true;
    }

    // Local origin a staged set seeds at. CORNER keeps the authored integer
    // `pendingBoundsMin()`; any other anchor derives its origin from the mode,
    // because that origin is half-integer and `pendingBoundsMin()` is an
    // `ivec3` that cannot carry it. Deriving is also strictly more
    // robust than trusting a recovered origin: the anchor fixes the local
    // layout by construction, so it survives a save taken while
    // REBUILD_GRID_VOXELS has the span in a re-voxelized arrangement.
    vec3 stagedOrigin() const {
        return anchor_ == EntityAnchor::CORNER ? vec3(pendingBoundsMin())
                                               : anchorOffset(anchor_, size_);
    }

    // Local origin of voxel index (0,0,0), in the pool-independent form staged
    // mode carries. A staged set keeps it verbatim in `pendingBoundsMin()`; a
    // pool-resident set recovers it from its seeded local position — both
    // seeding paths write `positions()[0] == origin` for a dense box, and
    // REBUILD_GRID_VOXELS rewrites only pool *colors* during a spin, so
    // `positions()[0]` stays the authored origin while rotating. Integer origins
    // (every dense-authored / size-ctor set) recover exactly; a non-CORNER
    // set's half-integer origin cannot survive an `ivec3`, which is why
    // `stagedOrigin()` re-derives that case from `anchor_` instead of reading
    // this back.
    ivec3 localOriginMin() const {
        if (!pendingVoxels().empty() || numVoxels_ <= 0) {
            return pendingBoundsMin();
        }
        return IRMath::roundVec3HalfUp(positions()[0].pos_);
    }

    // The set's authored, pool-independent per-voxel records — dense-box-index
    // ordered, `recordCount()` of them. Three sources in priority order: the
    // staging vector when staged; `rotationSourceVoxels()` when a GRID spin has
    // left the span in a re-voxelized arrangement (its non-emptiness IS that
    // state), so the authored snapshot rather than the frame's resampled
    // colors is what a save or a re-stage carries; otherwise the span. The
    // span is the fallback when the two sizes diverge (a rare span-clamp)
    // rather than risking a short read.
    std::span<const C_Voxel> authoredRecords() const {
        const std::span<const C_Voxel> staged = pendingVoxels();
        if (!staged.empty()) {
            return staged;
        }
        const std::size_t count = numVoxels_ > 0 ? static_cast<std::size_t>(numVoxels_) : 0u;
        const std::span<const C_Voxel> rotationSource = rotationSourceVoxels();
        if (rotationSource.size() == count) {
            return rotationSource;
        }
        return voxels();
    }

    // Edits are indexed in the authored local canvas, never rotated output slots.
    // Finish each batch with resyncAfterAuthoredEdits().
    std::span<C_Voxel> mutableAuthoredRecords() {
        const std::span<C_Voxel> staged = pendingVoxels();
        if (!staged.empty())
            return staged;
        const std::size_t count = numVoxels_ > 0 ? static_cast<std::size_t>(numVoxels_) : 0u;
        const std::span<C_Voxel> rotationSource = rotationSourceVoxels();
        if (rotationSource.size() == count)
            return rotationSource;
        return voxels();
    }

    void resyncAfterAuthoredEdits() {
        if (!pendingVoxels().empty()) {
            IRPrefab::Voxel::recomputeFaceOccupancy(pendingVoxels(), size_);
        } else if (
            numVoxels_ > 0 && rotationSourceVoxels().size() == static_cast<std::size_t>(numVoxels_)
        ) {
            IRPrefab::Voxel::recomputeFaceOccupancy(rotationSourceVoxels(), size_);
            // The GRID rebuild consumes this source on the next update. Do not
            // copy its current raster destination back over the edited source.
            markPoolRecordsChanged();
        } else {
            resyncAfterRawEdits();
        }
    }

    // Self-side half of the canvas-teardown re-stage: fold the
    // authored records and local origin back into `pendingVoxels()` /
    // `pendingBoundsMin()` — exactly the staged state `attachToCanvas` seeds
    // from — and forget the span and the canvas. The canvas that owns a set's
    // pool destroys that pool with itself, so `canvasEntity_`, `voxelStartIdx_`
    // and `numVoxels_` all stop meaning anything at once; re-staging rather
    // than re-targeting is forced, not stylistic, because span indices are
    // pool-relative and pointing them at a different pool would alias someone
    // else's voxels.
    //
    // Touches only this set. It does NOT return the span to the pool — that is
    // a reach into the canvas entity, which `engine/prefabs/CLAUDE.md`
    // §"Component method rules" keeps out of component methods. Pair it with
    // that release, in this order: capture the span descriptor, the priority
    // count and the canvas id first (the call zeroes all of them), let the
    // set recover its records while the pool storage they alias is still
    // live, then drop the priority contribution and deallocate. A set
    // detached without the pool release leaks its span.
    //
    // State derived from the span is dropped and re-derived by the next
    // `seedIntoPool`: the per-trixel-priority count is recounted from the
    // records (their tier bits travel with them), and the per-voxel transform
    // indices are re-stamped from `gpuTransformSlot_`, which is the set's own
    // (the slot allocator is world-scoped, not pool-scoped) and so survives.
    void detachToStaged() {
        // With the span gone, "the span is in a re-voxelized arrangement" stops
        // being a state this set can be in, so both arms drop the snapshot.
        if (numVoxels_ > 0) {
            // Recover the pool-independent form BEFORE the span views go away,
            // and copy it before `stage` replaces the block: a rotated set's
            // authored records live in that block.
            const std::span<const C_Voxel> authored = authoredRecords();
            const ivec3 origin = localOriginMin();
            stage(origin, std::vector<C_Voxel>(authored.begin(), authored.end()));
        } else {
            clearRotationSource();
        }
        numVoxels_ = 0;
        allocatedVoxels_ = 0;
        unadmittedDestinationCells_ = 0;
        voxelStartIdx_ = 0;
        perTrixelPriorityVoxelCount_ = 0;
        // A staged or empty set still had no span to release, but a saved
        // `canvasEntity_` naming a dying canvas is a dangling id either way.
        // Dropping it makes `attachToCanvas` resolve against the active canvas
        // rather than probing a destroyed entity.
        canvasEntity_ = IREntity::kNullEntity;
        noteOwnerChanged();
    }

  private:
    // Replace the block with one that holds @p voxels staged at @p boundsMin.
    void stage(ivec3 boundsMin, std::vector<C_Voxel> voxels) {
        m_storage.own(std::make_unique<detail::VoxelSetColdData>());
        m_storage.cold()->pendingVoxels_ = std::move(voxels);
        m_storage.cold()->pendingBoundsMin_ = boundsMin;
        releaseColdBlockIfUnused();
    }

    void releaseColdBlockIfUnused() {
        if (m_storage.cold()->holdsNothing()) {
            m_storage.borrow(m_storage.arrays());
        }
    }

    // The exit of a record mutator that moves no cull bound: queue the
    // record range and tell a static owner. A mutator that changes alpha or
    // position exits through `markPoolRecordsChanged`, which also evicts the
    // bounds. Either way a new record mutator resettles its entity.
    void notifyRecordsChanged(int first, int count) {
        if (count <= 0) {
            return;
        }
        IRPrefab::VoxelPool::withPoolByEntity(canvasEntity_, [&](C_VoxelPool &pool) {
            pool.markRecordsChanged(
                voxelStartIdx_ + static_cast<std::size_t>(first),
                static_cast<std::size_t>(count)
            );
        });
        noteOwnerChanged();
    }

    // One predictable branch on a dynamic entity's set.
    void noteOwnerChanged() {
        if (ownerStatic_) [[unlikely]] {
            IRPrefab::Static::noteChanged(ownerEntityId_);
        }
    }

    // Allocate a pool span on @p canvas and seed it from the dense box @p src
    // (row-major over `size_`), placing each local voxel position at
    // `origin + index`. @p origin is a `vec3`, not the authored `ivec3`
    // boundsMin, because a non-CORNER anchor's local origin is half-integer
    // (always so for GROUND, and on even axes for CENTER) — an integer origin
    // cannot express it. Binds the pool view, resyncs the pool
    // active-mask from per-voxel alpha, and recomputes face occupancy — leaving
    // the set pool-resident (`numVoxels_ > 0`), or empty (`numVoxels_ == 0`) on
    // an allocation mismatch. `size_` must already be set,
    // `src.size() == product(size_)`, and `perTrixelPriorityVoxelCount_` is
    // zero (a span-less set contributes no priority count).
    void seedIntoPool(vec3 origin, std::span<const C_Voxel> src, IREntity::EntityId canvas) {
        canvasEntity_ = canvas;
        const ivec3 extent = size_;
        const std::size_t requestedVoxels = src.size();
        auto [allocation, arrays] = IRPrefab::VoxelPool::allocateForSet(
            static_cast<unsigned int>(requestedVoxels),
            canvasEntity_
        );
        voxelStartIdx_ = allocation.startIndex_;

        numVoxels_ = static_cast<int>(IRMath::min(
            IRMath::min(allocation.positions_.size(), allocation.positionOffsets_.size()),
            IRMath::min(allocation.positionGlobals_.size(), allocation.voxels_.size())
        ));
        if (static_cast<std::size_t>(numVoxels_) != requestedVoxels) {
            IRE_LOG_ERROR(
                "VoxelSet seed allocation mismatch: requested={}, positions={}, voxels={}",
                requestedVoxels,
                allocation.positions_.size(),
                allocation.voxels_.size()
            );
            // Release whatever the allocator handed back: `numVoxels_` is the
            // min-span count, so a partial span is returned and an
            // out-of-voxels fall-through (no slots reserved, `numVoxels_ == 0`)
            // is a no-op. Zeroing `numVoxels_` keeps `onDestroy()`'s guard
            // correct.
            IRPrefab::VoxelPool::deallocate(
                voxelStartIdx_,
                static_cast<size_t>(numVoxels_),
                canvasEntity_
            );
            size_ = ivec3(0);
            numVoxels_ = 0;
            return;
        }
        m_storage.borrow(arrays);
        allocatedVoxels_ = numVoxels_;

        const vec3 originOffset{origin};
        const auto local = positions();
        const auto records = voxels();
        std::uint32_t priorityVoxels = 0;
        for (int x = 0; x < extent.x; ++x) {
            for (int y = 0; y < extent.y; ++y) {
                for (int z = 0; z < extent.z; ++z) {
                    const int idx = index3DtoIndex1D(ivec3(x, y, z), extent);
                    local[idx] = IRRender::VoxelGpuPosition{vec3(x, y, z) + originOffset, 0.0f};
                    records[idx] = src[idx];
                    priorityVoxels +=
                        (src[idx].reserved_ & VoxelReserved::kPriorityMask) != 0u ? 1u : 0u;
                }
            }
        }
        if (IRComponents::C_VoxelPool *pool =
                IRPrefab::VoxelPool::detail::poolForCanvas(canvasEntity_)) {
            pool->applyFogCarrierPolicy(records);
            // An owner adopted while the set was staged has no range in
            // this pool yet.
            if (ownerEntityId_ != IREntity::kNullEntity) {
                pool->setEntityIdForRange(
                    voxelStartIdx_,
                    static_cast<std::size_t>(numVoxels_),
                    ownerEntityId_
                );
            }
        }
        // Dense payload is a mix of active and inactive slots, so resync from
        // per-voxel alpha rather than the fast bulk path.
        markPoolRecordsChanged();
        if (masksActive()) {
            IRPrefab::VoxelPool::resyncRangeFromColors(voxelStartIdx_, numVoxels_, canvasEntity_);
        }
        IRPrefab::Voxel::recomputeFaceOccupancy(records, extent);
        // The records carry their priority tiers, so the per-set count and the
        // pool aggregate that gates the finalization decode are derived from
        // them rather than assumed zero — a set seeded from staged records
        // (post-load, or re-homed after a canvas teardown) keeps the tiers it
        // was authored with. Counts every slot regardless of alpha, like
        // `changeVoxelPriorityAll`: an over-count only costs the fast path.
        perTrixelPriorityVoxelCount_ = priorityVoxels;
        IRPrefab::VoxelPool::adjustPerTrixelPriorityVoxelCount(
            static_cast<int>(priorityVoxels),
            canvasEntity_
        );
        // A set routed through the GPU transform prepass keeps its slot across
        // a re-stage, but the per-voxel indices live in the pool, so the fresh
        // span must be pointed back at it. A skinned set lands on rigid follow;
        // its bone stamps come back through
        // `IRPrefab::JointTransform::seedVoxelBoneSlots`, which the seed pass
        // runs for every set it lands.
        if (gpuTransformSlot_ != IRRender::kVoxelTransformStatic) {
            IRPrefab::VoxelPool::setTransformIndexForRange(
                voxelStartIdx_,
                static_cast<std::size_t>(numVoxels_),
                gpuTransformSlot_,
                canvasEntity_
            );
        }
    }

    // The resync order after a raw `voxels()` edit: per-voxel rotation-source
    // mirror -> pool active-mask -> face occupancy.
    void resyncDerivedState() {
        mirrorAllToRotationSource();
        markPoolRecordsChanged();
        if (masksActive()) {
            IRPrefab::VoxelPool::resyncRangeFromColors(voxelStartIdx_, numVoxels_, canvasEntity_);
        }
        IRPrefab::Voxel::recomputeFaceOccupancy(voxels(), size_);
    }

    template <typename T>
    std::span<T> slice(std::span<T> IRRender::VoxelPoolAllocation::*field) const {
        const auto *arrays = m_storage.arrays();
        if (!arrays) {
            return {};
        }
        return (arrays->*field).subspan(voxelStartIdx_, static_cast<std::size_t>(numVoxels_));
    }

    detail::VoxelSetStorage m_storage;
};

static_assert(sizeof(C_VoxelSetNew) == 80);

} // namespace IRComponents

#endif /* COMPONENT_VOXEL_SET_H */
