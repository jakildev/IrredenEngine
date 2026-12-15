#ifndef GPU_INDIRECT_DISPATCH_H
#define GPU_INDIRECT_DISPATCH_H

#include <cstddef>
#include <cstdint>

namespace IRRender {

struct VoxelIndirectDispatchParams {
    std::uint32_t numGroupsX = 0;
    std::uint32_t numGroupsY = 0;
    std::uint32_t numGroupsZ = 0;
    std::uint32_t visibleCount = 0;
    std::uint32_t completedGroups = 0;
    std::uint32_t uniqueVisibleCount = 0;
    std::uint32_t winningVoxelCount = 0;
    std::uint32_t _padding = 0;
};
static_assert(
    sizeof(VoxelIndirectDispatchParams) == 32, "Indirect parameter ABI must remain 32 bytes"
);
static_assert(
    offsetof(VoxelIndirectDispatchParams, uniqueVisibleCount) == 5 * sizeof(std::uint32_t),
    "Visibility compact shaders write the unique count at indirect word 5"
);
static_assert(
    offsetof(VoxelIndirectDispatchParams, winningVoxelCount) == 6 * sizeof(std::uint32_t),
    "Voxel winner count shaders write the distinct count at indirect word 6"
);

// GPU indirect draw-args for the per-axis empty-cell compaction composite
// start with five uints byte-identical to GL's DrawElementsIndirectCommand and
// Metal's MTLDrawIndexedPrimitivesIndirectArguments,
// so one compaction kernel fills a buffer both backends issue an indirect
// instanced draw from. The compaction resets instanceCount to 0 and
// atomic-appends one occupied cell per increment (the append index is the
// instance id); indexCount is the quad index count, the rest stay 0. Padded to
// 32 B; the three per-axis structs are spaced kPerAxisCellIndirectStrideBytes
// apart so each sits at an SSBO-bindRange-aligned offset for the compaction
// write (mirrors VoxelIndirectDispatchParams's kPerAxisSsboAlignBytes spacing).
struct PerAxisCellDrawCommand {
    std::uint32_t indexCount = 0;
    std::uint32_t instanceCount = 0;
    std::uint32_t firstIndex = 0;
    std::uint32_t baseVertex = 0;
    std::uint32_t baseInstance = 0;
    std::uint32_t _padding[3] = {};
};
constexpr std::ptrdiff_t kPerAxisCellIndirectStrideBytes = 256;

// Per-axis empty-cell compaction also feeds the GPU compute stages (AO /
// sun-shadow / lighting / resolve-scatter) via indirect dispatch, so they
// process only occupied cells instead of the full worst-case (2W)(W+H) grid.
// A VoxelIndirectDispatchParams block (numGroupsX/Y/Z, visibleCount) sits in each
// axis's 256 B slot-26 region at a fixed offset ABOVE the 32 B
// PerAxisCellDrawCommand so the draw-indirect args and the compute-indirect args
// coexist in one region. The compaction (c_per_axis_cell_compact) only
// atomic-appends into instanceCount; a separate cheap c_per_axis_cell_finalize
// pass then derives numGroupsX/Y/Z + visibleCount from that final count (split
// out to keep the compaction's hot full-grid scan barrier-free).
// `dispatchComputeIndirect` reads numGroupsX/Y/Z from that offset; the compute
// kernels read `visibleCount` from the same SSBO region for the in-shader bound
// guard.
constexpr std::ptrdiff_t kPerAxisCellDispatchArgsOffsetBytes = 32;
// Axis zero also owns the overflow dispatch, authored from the settled append
// count by c_per_axis_cell_finalize and consumed by both overflow passes: the
// relight in LIGHTING_TO_TRIXEL and the fog paint in FOG_TO_TRIXEL.
constexpr std::ptrdiff_t kOverflowLightingDispatchArgsOffsetBytes = 64;
static_assert(
    kOverflowLightingDispatchArgsOffsetBytes >=
    kPerAxisCellDispatchArgsOffsetBytes + sizeof(VoxelIndirectDispatchParams)
);
static_assert(
    kOverflowLightingDispatchArgsOffsetBytes + sizeof(VoxelIndirectDispatchParams) <=
    kPerAxisCellIndirectStrideBytes
);
// Threads per per-axis compute workgroup. c_per_axis_cell_finalize sets numGroups
// to a capped 2-D grid of divCeil(occupiedCount, kPerAxisCellComputeTile)
// workgroups; each consumer kernel recovers its flat list index as
// (groupId.x + groupId.y*numGroupsX)*tile + localInvocationIndex. This value has
// no compile-time tie to the shaders — it must stay 16*16 to match the
// local_size_x/y = 16 declared independently in each of the six consumer
// kernels' GLSL + Metal twins (c_compute_voxel_ao, c_compute_sun_shadow,
// c_lighting_to_trixel, c_fog_to_trixel, c_resolve_per_axis_screen_depth,
// c_trixel_glitch_per_axis_mark). Changing any one kernel's group size without
// updating this constant AND the other eleven files silently misaligns the
// cell recovery (skipped or duplicated cells, no compiler/runtime diagnostic).
constexpr std::uint32_t kPerAxisCellComputeTile = 256;

} // namespace IRRender

#endif /* GPU_INDIRECT_DISPATCH_H */
