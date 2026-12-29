#ifndef SYSTEM_BUILD_LIGHT_OCCLUSION_GRID_H
#define SYSTEM_BUILD_LIGHT_OCCLUSION_GRID_H

// Builds the camera-anchored 3D light-occlusion bitfield and uploads
// it to the SSBO at `kBufferIndex_LightOcclusionGrid` for the
// light-volume propagation (`COMPUTE_LIGHT_VOLUME`) and voxel AO
// (`COMPUTE_VOXEL_AO`) compute shaders. With AO on, the voxel half is
// rasterized over the whole window and kept until one of its inputs changes
// (`System<BUILD_LIGHT_OCCLUSION_GRID>::FullWindowKey`).
//
// Must run at the **start of RENDER**, before `VOXEL_TO_TRIXEL_STAGE_1`,
// so light-volume propagation sees the current frame's voxel state.
//
// The SSBO carries two parallel bitfields after the
// `LightOcclusionGridHeader`: the voxel bitfield (consumed by
// `c_propagate_light_volume`) and the **light-blocker bitfield**
// (consumed only by `c_propagate_light_volume`). The blocker bitfield
// rasterizes SDFs of `C_ShapeDescriptor + C_LightBlocker(blocksLOS_=true)`
// entities so they occlude point/spot light propagation, restoring the
// SDF line-of-sight blocking. AO reads only the voxel bitfield; the
// light-blocker bitfield remains exclusive to light propagation.
//
// The system selects the main rendering canvas via
// `<C_VoxelPool, C_TrixelCanvasRenderBehavior>` and the
// `useCameraPositionIso_` flag — same gate `COMPUTE_LIGHT_VOLUME` uses.
// Bitfield storage lives in `SystemParams` (no per-canvas component opt-in).
//
#include <irreden/ir_entity.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_profile.hpp>
#include <irreden/render/gpu_stage_timing.hpp>
#include <irreden/render/gpu_stage_timing_observer.hpp>
#include <irreden/render/ir_render_types.hpp>

#include <irreden/entity/components/component_world_transform.hpp>
#include <irreden/render/components/component_canvas_camera.hpp>
#include <irreden/render/components/component_detached_canvas.hpp>
#include <irreden/render/components/component_light_blocker.hpp>
#include <irreden/render/components/component_trixel_canvas_render_behavior.hpp>
#include <irreden/render/camera.hpp>
#include <irreden/voxel/components/component_shape_descriptor.hpp>
#include <irreden/voxel/components/component_voxel_pool.hpp>
#include <irreden/render/detail/camera_anchor.hpp>
#include <irreden/render/light_occlusion_domain.hpp>
#include <irreden/math/sdf.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

using namespace IRComponents;
using namespace IRMath;
using namespace IRRender;

namespace IRSystem {

/// Edge length of the camera-anchored light-occlusion grid the SSBO is
/// sized for — 256³ = 2 MB voxel bitfield + 2 MB blocker bitfield.
constexpr int kMaxLightOcclusionGridSideVoxels = 256;

/// SSBO layout: a 16-byte header carrying the camera-
/// anchored `worldOriginVoxel` followed by two parallel bitfields — the
/// voxel-existence grid (consumed by `c_propagate_light_volume` and
/// `c_compute_voxel_ao`) followed by the light-blocker grid (consumed only by
/// `c_propagate_light_volume`, populated from `C_ShapeDescriptor +
/// C_LightBlocker` entities). Both bitfields share the same camera-
/// anchored layout so a single world→local index translation works for
/// either lookup.
constexpr std::size_t kLightOcclusionHeaderByteSize = sizeof(LightOcclusionGridHeader);
constexpr std::size_t kLightOcclusionBitfieldByteSize =
    (static_cast<std::size_t>(kMaxLightOcclusionGridSideVoxels) *
     static_cast<std::size_t>(kMaxLightOcclusionGridSideVoxels) *
     static_cast<std::size_t>(kMaxLightOcclusionGridSideVoxels)) /
    8u;
constexpr std::size_t kLightOcclusionBitfieldUintCount =
    kLightOcclusionBitfieldByteSize / sizeof(std::uint32_t);
constexpr std::size_t kLightOcclusionSSBOByteSize =
    kLightOcclusionHeaderByteSize + 2u * kLightOcclusionBitfieldByteSize;

/// Byte offset of the light-blocker bitfield region inside
/// `LightOcclusionGridBuffer`. The propagate shader indexes the same
/// `uint[]` as the voxel bitfield, just shifted by
/// `kLightOcclusionBitfieldUintCount`.
constexpr std::size_t kLightBlockerBitfieldByteOffset =
    kLightOcclusionHeaderByteSize + kLightOcclusionBitfieldByteSize;

namespace detail {

/// Index helpers for both bitfields (voxel existence + light blockers).
/// The two bitfields mirror the same 256³ camera-anchored layout —
/// `[z][y][x]` row-major, LSB = cell 0 — so the math is identical. Both
/// the CPU rasterizer here and the GPU lookup must use the same
/// encoding — see `c_propagate_light_volume.glsl::voxelOcclusionGetBit`
/// and `lightBlockerGetBit`.
inline bool gridInBounds(int wx, int wy, int wz, const ivec3 &origin) {
    constexpr int kHalf = kMaxLightOcclusionGridSideVoxels / 2;
    const int lx = wx - origin.x;
    const int ly = wy - origin.y;
    const int lz = wz - origin.z;
    return lx >= -kHalf && lx < kHalf && ly >= -kHalf && ly < kHalf && lz >= -kHalf && lz < kHalf;
}

inline std::size_t gridFlatIndex(int wx, int wy, int wz, const ivec3 &origin) {
    constexpr std::size_t kHalf = kMaxLightOcclusionGridSideVoxels / 2;
    constexpr std::size_t kSize = kMaxLightOcclusionGridSideVoxels;
    const std::size_t x = static_cast<std::size_t>(wx - origin.x) + kHalf;
    const std::size_t y = static_cast<std::size_t>(wy - origin.y) + kHalf;
    const std::size_t z = static_cast<std::size_t>(wz - origin.z) + kHalf;
    return (z * kSize + y) * kSize + x;
}

inline void
gridSetBit(std::vector<std::uint32_t> &bitfield, int wx, int wy, int wz, const ivec3 &origin) {
    if (!gridInBounds(wx, wy, wz, origin))
        return;
    const std::size_t flat = gridFlatIndex(wx, wy, wz, origin);
    bitfield[flat >> 5u] |= (1u << (flat & 31u));
}

/// Read-side mirror of `gridSetBit` — out-of-range reads `false`, the same
/// answer `c_propagate_light_volume`'s bit lookups give for a coordinate
/// outside the 256^3 window.
inline bool
gridGetBit(const std::vector<std::uint32_t> &bitfield, int wx, int wy, int wz, const ivec3 &origin) {
    if (!gridInBounds(wx, wy, wz, origin))
        return false;
    const std::size_t flat = gridFlatIndex(wx, wy, wz, origin);
    return (bitfield[flat >> 5u] >> (flat & 31u)) & 1u;
}

inline bool
chunkIntersectsDomain(const ChunkWorldBounds &bounds, const LightOcclusionDomain &domain) {
    if (bounds.empty() || !domain.populated_) {
        return false;
    }
    constexpr float kCellHalfExtent = 0.5f;
    return bounds.worldMax_.x + kCellHalfExtent >= static_cast<float>(domain.min_.x) &&
           bounds.worldMin_.x - kCellHalfExtent <= static_cast<float>(domain.max_.x) &&
           bounds.worldMax_.y + kCellHalfExtent >= static_cast<float>(domain.min_.y) &&
           bounds.worldMin_.y - kCellHalfExtent <= static_cast<float>(domain.max_.y) &&
           bounds.worldMax_.z + kCellHalfExtent >= static_cast<float>(domain.min_.z) &&
           bounds.worldMin_.z - kCellHalfExtent <= static_cast<float>(domain.max_.z);
}

inline constexpr std::size_t kLightOcclusionWorldBoundsRefreshBudget = 64;

struct LightOcclusionChunkWalkResult {
    std::uint32_t visited_ = 0;
    std::uint32_t total_ = 0;
    std::uint32_t staleVisited_ = 0;
    std::uint32_t worldBoundsRebuilt_ = 0;
};

/// Pay world-bounds debt for one frame: everything when stage 1 will cull from
/// world bounds, otherwise at most @p refreshBudget chunks, oldest first. The
/// result carries no visits.
inline LightOcclusionChunkWalkResult refreshLightOcclusionWorldBounds(
    C_VoxelPool &pool,
    std::size_t refreshBudget,
    bool refreshAllWorldBounds,
    IRRender::CpuPhaseTiming &refreshTiming
) {
    LightOcclusionChunkWalkResult result;
    result.total_ = static_cast<std::uint32_t>(pool.getChunkCount());
    IRRender::ScopedCpuPhaseTimer timer{refreshTiming};
    pool.prepareChunkWorldBounds();
    const std::size_t budget =
        refreshAllWorldBounds ? static_cast<std::size_t>(result.total_) : refreshBudget;
    result.worldBoundsRebuilt_ =
        static_cast<std::uint32_t>(pool.refreshOldestChunkWorldBounds(budget));
    return result;
}

inline LightOcclusionChunkWalkResult populateLightOcclusionGrid(
    C_VoxelPool &pool,
    const LightOcclusionDomain &domain,
    const ivec3 &origin,
    std::size_t refreshBudget,
    bool refreshAllWorldBounds,
    std::vector<std::uint32_t> &bitfield,
    IRRender::CpuPhaseTiming &refreshTiming,
    IRRender::CpuPhaseTiming &visitTiming
) {
    LightOcclusionChunkWalkResult result =
        refreshLightOcclusionWorldBounds(pool, refreshBudget, refreshAllWorldBounds, refreshTiming);

    const auto &globals = pool.getPositionGlobals();
    const auto &colors = pool.getColors();
    const int liveCount = pool.getLiveVoxelCount();
    {
        IRRender::ScopedCpuPhaseTimer timer{visitTiming};
        for (std::size_t chunk = 0; chunk < result.total_; ++chunk) {
            const bool current = pool.isChunkWorldBoundsCurrent(chunk);
            if (current && !chunkIntersectsDomain(pool.chunkWorldBounds(chunk), domain)) {
                continue;
            }
            ++result.visited_;
            if (!current) {
                ++result.staleVisited_;
            }
            const int begin = static_cast<int>(chunk) * IRRender::kVoxelChunkSize;
            const int end = IRMath::min(begin + IRRender::kVoxelChunkSize, liveCount);
            for (int i = begin; i < end; ++i) {
                if (colors[i].color_.alpha_ == 0)
                    continue;
                const ivec3 cell = IRMath::roundVec3HalfUp(globals[i].pos_);
                if (domain.contains(cell)) {
                    gridSetBit(bitfield, cell.x, cell.y, cell.z, origin);
                }
            }
        }
    }
    return result;
}

/// Read-only view over one frame's occlusion mirror, indexed with the
/// producer's own origin (`System<BUILD_LIGHT_OCCLUSION_GRID>::origin_`) —
/// never the light volume's, which currently agrees with it but remains a
/// distinct value. `occluded` ORs the voxel and
/// blocker bitfields, mirroring `c_propagate_light_volume`'s neighbor gate
/// (`voxelOcclusionGetBit || lightBlockerGetBit`) exactly — this struct IS
/// the parity invariant between the CPU seed-relocation search and the GPU
/// propagate pass.
struct LightOcclusionGridView {
    const std::vector<std::uint32_t> *voxel_ = nullptr;
    const std::vector<std::uint32_t> *blocker_ = nullptr;
    ivec3 origin_{};
    /// True only when the producer rebuilt the mirror, or confirmed it still
    /// current, on the frame this view was handed out. Fail-closed (`false`) by default so a view
    /// that nobody stamped reads invalid rather than answering from stale bits.
    ///
    /// The pointers alone are NOT a liveness test: `occlusionView()` always
    /// returns both, so a pointer-only `valid()` is true before the grid has
    /// ever been built AND after the producer has stopped building it. The
    /// never-built case is harmless (an all-zero bitfield reads unoccluded,
    /// i.e. today's behaviour), but the *stopped-being-built* case is not —
    /// BUILD and `COMPUTE_LIGHT_VOLUME` filter different archetypes
    /// (`C_VoxelPool` vs `C_CanvasLightVolume`), so a scene where COMPUTE
    /// matches and BUILD does not is reachable, and the view would keep
    /// answering from an arbitrarily old `(origin_, bitfield)` pair — long
    /// enough to relocate a seed off a wall that no longer exists.
    bool populated_ = false;

    bool valid() const { return voxel_ != nullptr && blocker_ != nullptr && populated_; }

    bool occluded(const ivec3 &world) const {
        return gridGetBit(*voxel_, world.x, world.y, world.z, origin_) ||
               gridGetBit(*blocker_, world.x, world.y, world.z, origin_);
    }
};

/// Rasterize one `C_ShapeDescriptor`'s interior cells
/// (`IRMath::SDF::forEachInteriorCell`) into the light-blocker bitfield,
/// clipped to the camera-anchored window. Cost is bounded by the shape's
/// clipped AABB volume.
inline void rasterizeShapeBlocker(
    const C_ShapeDescriptor &shape,
    const vec3 &shapeWorldPos,
    std::vector<std::uint32_t> &bitfield,
    const ivec3 &origin
) {
    constexpr int kHalf = kMaxLightOcclusionGridSideVoxels / 2;
    IRMath::SDF::forEachInteriorCell(
        static_cast<IRMath::SDF::ShapeType>(shape.shapeType_),
        shape.params_,
        shapeWorldPos,
        origin - ivec3(kHalf),
        origin + ivec3(kHalf - 1),
        [&](ivec3 cell) { gridSetBit(bitfield, cell.x, cell.y, cell.z, origin); }
    );
}

/// Iterate every `C_ShapeDescriptor + C_LightBlocker + C_WorldTransform`
/// entity and rasterize the opt-in (`blocksLOS_=true`) blockers into the
/// supplied bitfield. Uses the batched-archetype-query pattern (no
/// per-entity getComponent in the tick). Returns the number of shapes
/// rasterized so the caller can skip the subData upload when no
/// blockers exist (the common case for demos that opt out at the
/// `C_LightBlocker{false, ...}` flag level).
inline std::size_t rasterizeAllBlockers(std::vector<std::uint32_t> &bitfield, const ivec3 &origin) {
    const auto include =
        IREntity::getArchetype<C_ShapeDescriptor, C_LightBlocker, C_WorldTransform>();
    const auto nodes = IREntity::queryArchetypeNodesSimple(include);
    std::size_t rasterized = 0;
    for (auto *node : nodes) {
        auto &shapes = IREntity::getComponentData<C_ShapeDescriptor>(node);
        auto &blockers = IREntity::getComponentData<C_LightBlocker>(node);
        auto &transforms = IREntity::getComponentData<C_WorldTransform>(node);
        for (int i = 0; i < node->length_; ++i) {
            if (!blockers[i].blocksLOS_)
                continue;
            rasterizeShapeBlocker(shapes[i], transforms[i].translation_, bitfield, origin);
            ++rasterized;
        }
    }
    return rasterized;
}

} // namespace detail

template <> struct System<BUILD_LIGHT_OCCLUSION_GRID> {
    /// Every input of a full-window voxel raster. The lights are not one: the
    /// window contains any domain they can read.
    struct FullWindowKey {
        VoxelPoolIdentity::Token pool_;
        IREntity::EntityId canvas_ = IREntity::kNullEntity;
        std::uint64_t occupancyRevision_ = 0;
        std::uint64_t contentGeneration_ = 0;
        ivec3 origin_{};

        bool operator==(const FullWindowKey &) const = default;
    };

    Buffer *ssbo_ = nullptr;
    LightOcclusionGridHeader header_{};
    /// CPU mirror of the voxel-existence bitfield, allocated once
    /// at `create()` and reused every frame.
    std::vector<std::uint32_t> voxelBitfield_{};
    /// What `voxelBitfield_` holds while it is a complete full-window raster;
    /// empty when it is cropped to the local lights or not yet built.
    std::optional<FullWindowKey> retainedWindow_{};
    /// CPU mirror of the light-blocker bitfield. Allocated once at
    /// `create()` and reused every frame.
    std::vector<std::uint32_t> blockerBitfield_{};
    /// True when the previous frame uploaded a non-empty blocker
    /// bitfield. We need to do an explicit zero-upload one more
    /// time after the last blocker disappears, so the GPU side
    /// stops blocking light. After that, both CPU clear and GPU
    /// upload are skipped while the scene contains zero
    /// `C_LightBlocker(blocksLOS_=true)` shapes — the common case.
    bool prevFrameHadBlockers_ = false;
    /// Camera-anchored origin of the current frame's grid. Set by
    /// the per-entity tick, consumed by the end-tick upload.
    ivec3 origin_{};
    /// Set true by the per-entity tick, false at the end of
    /// end-tick. Guards the SSBO upload when no canvas matched the
    /// archetype this frame (defensive — the system normally runs
    /// once per frame on the main canvas).
    bool ranThisFrame_ = false;
    /// Whether the per-entity tick rebuilt the mirror, or confirmed it still
    /// current, on the CURRENT frame. Cleared in `beginTick` (which fires every frame even when the
    /// archetype is empty) and set by `tick`, so it stays true for the rest
    /// of the frame — unlike `ranThisFrame_`, which `endTick` clears before
    /// any later system could read it. Stamped into
    /// `LightOcclusionGridView::populated_`; see that field for why a
    /// pointer-only validity test is not enough.
    bool gridLiveThisFrame_ = false;
    // The cull viewport singleton, resolved in beginTick for the per-canvas
    // tick.
    IRComponents::C_CullViewport *cullViewport_ = nullptr;

    /// Read-side occupancy query for the later-pipeline-group consumer
    /// `COMPUTE_LIGHT_VOLUME`.
    ///
    /// **`BUILD_LIGHT_OCCLUSION_GRID` must stay in its own pipeline group,
    /// ordered ahead of every consumer of this view.** Co-scheduling it with
    /// a consumer in one multi-system group is a **data race**, not a
    /// one-frame staleness: `executePipeline` dispatches a group's members
    /// across the worker pool via `IRJob::parallelFor` at grain 1
    /// (`engine/system/src/system_manager.cpp`), so a co-scheduled consumer
    /// would call `occluded()` — reading `voxelBitfield_`, `blockerBitfield_`
    /// and `origin_` — while this system's `tick` is `std::fill`-ing
    /// `voxelBitfield_` and reassigning `origin_`. That is a torn read of the
    /// bitfield and a mismatched `(origin_, bitfield)` pair.
    ///
    /// **The pipeline-group validator cannot catch this.**
    /// `validateAllPipelineGroups` composes its conflict test from the
    /// *component* access descriptor (`system_access.hpp`; `AlsoReads<C>` /
    /// `AlsoWrites<C>` widen it to foreign entities' components, and that is
    /// the whole vocabulary). A
    /// `getSystemParams<System<BUILD_LIGHT_OCCLUSION_GRID>>(...)` read of
    /// another system's `SystemParams` is not expressible in that descriptor,
    /// so the pair validates clean. This comment is the only thing standing
    /// where the validator would be — do not treat a green validate as
    /// permission to group them.
    ///
    /// Every registration site is safe today: all of them go through
    /// `createPipeline` / `registerPipeline`, which emit one singleton group
    /// per system, so this system's `endTick` (where the blocker half is
    /// rasterized) completes before any consumer ticks.
    detail::LightOcclusionGridView occlusionView() const {
        return detail::LightOcclusionGridView{
            &voxelBitfield_, &blockerBitfield_, origin_, gridLiveThisFrame_};
    }

    void tick(
        IREntity::EntityId canvasEntity,
        C_VoxelPool &pool,
        const C_TrixelCanvasRenderBehavior &behavior
    ) {
        IR_PROFILE_FUNCTION(IR_PROFILER_COLOR_RENDER);
        if (!behavior.useCameraPositionIso_)
            return;

        // Re-center on the iso camera each frame. The CPU
        // bitfield producer and the GPU consumer both translate world→local
        // against `origin_` / `worldOriginVoxel` so the populate path stays
        // origin-agnostic. The anchor pins with the light
        // volume's anchor while frozen (engine/render/CLAUDE.md invariant
        // 1: this system reads the pinned ANCHOR only, never the cull
        // viewport).
        origin_ = IRRender::detail::frozenAwareCameraAnchorVoxel(*cullViewport_);
        detail::LightOcclusionDomain requiredDomain =
            detail::lightOcclusionDomain(canvasEntity, origin_);
        if (IRRender::getAOEnabled()) {
            detail::includeOcclusionWindow(
                requiredDomain,
                origin_,
                kMaxLightOcclusionGridSideVoxels / 2
            );
        }
        const bool refreshAllWorldBounds =
            IRRender::isSpatialViewEnabled() || IRPrefab::Camera::getYawSplit().second != 0.0f;
        buildVoxelGrid(canvasEntity, pool, requiredDomain, refreshAllWorldBounds);
    }

    /// Bring `voxelBitfield_` up to date over @p requiredDomain for `origin_`
    /// and record the frame's chunk accounting. A domain that covers the whole
    /// window is kept while its `FullWindowKey` holds; a smaller one is
    /// rasterized every frame.
    detail::LightOcclusionChunkWalkResult buildVoxelGrid(
        IREntity::EntityId canvasEntity,
        C_VoxelPool &pool,
        const detail::LightOcclusionDomain &requiredDomain,
        bool refreshAllWorldBounds
    ) {
        auto &phaseTiming = IRRender::buildLightOcclusionGridTiming();
        detail::LightOcclusionChunkWalkResult chunkResult;
        if (!requiredDomain.populated_) {
            chunkResult.total_ = static_cast<std::uint32_t>(pool.getChunkCount());
            phaseTiming.recordChunks(0, chunkResult.total_);
            return chunkResult;
        }

        constexpr int kHalf = kMaxLightOcclusionGridSideVoxels / 2;
        const bool fullWindow = requiredDomain.contains(origin_ - ivec3(kHalf)) &&
                                requiredDomain.contains(origin_ + ivec3(kHalf - 1));
        const FullWindowKey key{
            pool.lifetimeIdentity().token(),
            canvasEntity,
            pool.getOccupancyRevision(),
            pool.getContentGeneration(),
            origin_
        };
        if (fullWindow && retainedWindow_ == key) {
            chunkResult = detail::refreshLightOcclusionWorldBounds(
                pool,
                detail::kLightOcclusionWorldBoundsRefreshBudget,
                refreshAllWorldBounds,
                phaseTiming.refresh_
            );
            // Zero samples keep both phase means per frame, not per raster.
            phaseTiming.clear_.record(0.0);
            phaseTiming.visit_.record(0.0);
        } else {
            {
                IRRender::ScopedCpuPhaseTimer timer{phaseTiming.clear_};
                IR_PROFILE_BLOCK("BuildLightOcclusionGrid::Clear", IR_PROFILER_COLOR_RENDER);
                std::fill(voxelBitfield_.begin(), voxelBitfield_.end(), 0u);
            }
            IR_PROFILE_BLOCK("BuildLightOcclusionGrid::Populate", IR_PROFILER_COLOR_RENDER);
            chunkResult = detail::populateLightOcclusionGrid(
                pool,
                requiredDomain,
                origin_,
                detail::kLightOcclusionWorldBoundsRefreshBudget,
                refreshAllWorldBounds,
                voxelBitfield_,
                phaseTiming.refresh_,
                phaseTiming.visit_
            );
            retainedWindow_ = fullWindow ? std::optional<FullWindowKey>(key) : std::nullopt;
        }
        phaseTiming.recordChunks(
            chunkResult.visited_,
            chunkResult.total_,
            chunkResult.staleVisited_,
            chunkResult.worldBoundsRebuilt_
        );

        ranThisFrame_ = true;
        gridLiveThisFrame_ = true;
        return chunkResult;
    }

    /// Start a frame with no grid published. A frame that published none also
    /// ends the reuse, so a canvas that stops matching never resumes on the
    /// raster it left behind.
    void openFrame() {
        if (!gridLiveThisFrame_) {
            retainedWindow_.reset();
        }
        gridLiveThisFrame_ = false;
    }

    void beginTick() {
        // Clear before the per-entity ticks, never in endTick: consumers read
        // occlusionView() later in the SAME frame, so the liveness stamp has
        // to survive until the frame ends (see gridLiveThisFrame_). beginTick
        // fires even when the archetype is empty, which is exactly the case
        // this guards — a scene that stops matching BUILD's filter leaves the
        // flag false instead of pinning it true at the last frame it ran.
        openFrame();
        cullViewport_ = &IRRender::cullViewportSingleton();
        ssbo_->bindBase(BufferTarget::SHADER_STORAGE, kBufferIndex_LightOcclusionGrid);
    }

    /// Rasterize this frame's light blockers. Returns whether the GPU's
    /// blocker region must be uploaded: when there are blockers this frame, or
    /// there were last frame (so the GPU's stale bits are zeroed exactly once
    /// on the transition to empty).
    bool populateBlockers() {
        IR_PROFILE_BLOCK("BuildLightOcclusionGrid::PopulateBlockers", IR_PROFILER_COLOR_RENDER);
        const bool hadBlockers = prevFrameHadBlockers_;
        // Skip the 2 MB memset when we know the bitfield is already all-zero.
        if (hadBlockers) {
            std::fill(blockerBitfield_.begin(), blockerBitfield_.end(), 0u);
        }
        prevFrameHadBlockers_ = detail::rasterizeAllBlockers(blockerBitfield_, origin_) > 0;
        return prevFrameHadBlockers_ || hadBlockers;
    }

    void endTick() {
        if (!ranThisFrame_)
            return;
        const bool uploadBlockers = populateBlockers();

        {
            IRRender::ScopedCpuPhaseTimer timer{IRRender::buildLightOcclusionGridTiming().upload_};
            IR_PROFILE_BLOCK("BuildLightOcclusionGrid::Upload", IR_PROFILER_COLOR_RENDER);
            header_.worldOriginVoxel_ = ivec4(origin_.x, origin_.y, origin_.z, 0);
            ssbo_->subData(0, kLightOcclusionHeaderByteSize, &header_);
            ssbo_->subData(
                static_cast<std::ptrdiff_t>(kLightOcclusionHeaderByteSize),
                voxelBitfield_.size() * sizeof(std::uint32_t),
                voxelBitfield_.data()
            );
            if (uploadBlockers) {
                ssbo_->subData(
                    static_cast<std::ptrdiff_t>(kLightBlockerBitfieldByteOffset),
                    blockerBitfield_.size() * sizeof(std::uint32_t),
                    blockerBitfield_.data()
                );
            }
        }
        ranThisFrame_ = false;
    }

    static SystemId create() {
        IRRender::ensureCullViewportSingleton();
        IRRender::createNamedResource<Buffer>(
            "LightOcclusionGridBuffer",
            nullptr,
            kLightOcclusionSSBOByteSize,
            BUFFER_STORAGE_DYNAMIC,
            BufferTarget::SHADER_STORAGE,
            kBufferIndex_LightOcclusionGrid
        );

        // Camera-owned and detached canvases hold private model-space pools,
        // never world occluders.
        SystemId systemId = registerSystem<
            BUILD_LIGHT_OCCLUSION_GRID,
            C_VoxelPool,
            C_TrixelCanvasRenderBehavior,
            Exclude<C_CanvasCamera, C_DetachedCanvas>>("BuildLightOcclusionGrid");
        auto *p = getSystemParams<System<BUILD_LIGHT_OCCLUSION_GRID>>(systemId);
        p->ssbo_ = IRRender::getNamedResource<Buffer>("LightOcclusionGridBuffer");
        p->voxelBitfield_.assign(kLightOcclusionBitfieldUintCount, 0u);
        p->blockerBitfield_.assign(kLightOcclusionBitfieldUintCount, 0u);
        // The SSBO is created with `nullptr` initial data, so the
        // blocker region's contents are undefined until the system
        // first uploads. Push a zero-fill once at init so the
        // propagate shader's `lightBlockerGetBit` returns false on the
        // first frame even when no `C_LightBlocker` entities exist.
        p->ssbo_->subData(
            static_cast<std::ptrdiff_t>(kLightBlockerBitfieldByteOffset),
            p->blockerBitfield_.size() * sizeof(std::uint32_t),
            p->blockerBitfield_.data()
        );
        IRRender::tagGpuStage(systemId, "buildLightOcclusionGrid");
        return systemId;
    }
};

} // namespace IRSystem

#endif /* SYSTEM_BUILD_LIGHT_OCCLUSION_GRID_H */
