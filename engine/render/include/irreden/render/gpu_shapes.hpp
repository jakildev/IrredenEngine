#ifndef GPU_SHAPES_H
#define GPU_SHAPES_H

#include <irreden/ir_math.hpp>
#include <irreden/math/sdf.hpp>
#include <cstddef>
#include <cstdint>

namespace IRRender {

/// Sentinel `entityTransformIndex` marking a voxel as CPU-direct (static):
/// the GPU voxel-position prepass skips it, leaving its binding-5 slot exactly
/// as the CPU pending-range flush wrote it. Every voxel defaults to this, so a
/// scene with no GPU-transformed voxels is byte-identical to the pre-prepass path.
/// The prepass reads the per-voxel slot from the `.w` lane of its local-position
/// SSBO (binding `kBufferIndex_LocalVoxelPositions`, bit-cast to uint) rather
/// than a dedicated buffer — Metal caps buffer indices at 30 and the engine
/// already fills 0..30, so packing the slot into the otherwise-unused padding
/// lane avoids spending a scarce binding point.
constexpr std::uint32_t kVoxelTransformStatic = 0xFFFFFFFFu;
/// Cap on concurrently GPU-transformed voxel sets (= EntityTransformBuffer slots).
/// A set whose `gpuTransformSlot_` meets or exceeds this stays on the CPU path.
/// Matches the `GpuVoxelTransform` array size allocated by `UPDATE_VOXEL_POSITIONS_GPU`.
constexpr int kMaxGpuVoxelTransforms = 4096;

/// Skeletal joint transforms share the same binding-18 `EntityTransformBuffer`:
/// consuming per-voxel transform slots is the same operation a per-bone skin matrix needs.
/// The 4096-slot budget is partitioned so the two allocators can't collide and
/// the prepass's contiguous `[0, maxSlotUsed_]` re-upload can never clobber a
/// joint slot: dynamic voxel-set slots grow UP from 0 and stop at
/// `kJointTransformSlotBase`; `UPDATE_JOINT_MATRICES` carves contiguous joint
/// blocks DOWN from `kMaxGpuVoxelTransforms`. The reserved high region holds
/// `kMaxGpuJointTransforms` slots — e.g. ~34 thirty-joint skeletons, or 1024
/// single-joint rigs — leaving the low region for voxel-set transforms.
constexpr int kMaxGpuJointTransforms = 1024;
/// First slot of the reserved joint region; voxel-set transforms use `[0, this)`.
constexpr int kJointTransformSlotBase = kMaxGpuVoxelTransforms - kMaxGpuJointTransforms;

/// One per GPU-transformed voxel-set, indexed by `C_VoxelSetNew::gpuTransformSlot_`
/// (and by each owned voxel's per-voxel transform index). The compute prepass
/// computes `world = modelToWorld_ * vec4(localPos, 1)`, so this carries the full
/// SO(3)+translation (built CPU-side via `IRMath::sqtToMat4`). Column-major
/// `mat4` matches the GLSL `mat4` / Metal `float4x4` layout byte-for-byte (64 B).
/// Generic by design: the prepass does not distinguish entity transforms from
/// skeletal bone transforms.
struct GpuVoxelTransform {
    IRMath::mat4 modelToWorld_ = IRMath::mat4(1.0f);
};

struct GPUUpdateParams {
    int voxelCount_ = 0;
    int padding_[3] = {};
};

/// Cell groups one detached re-voxelize dispatch can resample. A pool hosting
/// more runs `ceil(groups / this)` dispatches; the kernels size their group
/// array from the same number.
constexpr int kRevoxelizeGroupsPerDispatch = 32;

/// One cell group of a detached re-voxelize pool: a rigid voxel set resampled
/// into the pool's shared dest lattice under its own pose. Its dest cells
/// occupy the contiguous slot range `[srcGridMin_.w, srcGridMin_.w +
/// destBase_.w³)`, and its source occupancy+color grid starts at word
/// `srcGridDims_.w` of the pool's concatenated source-grid buffer.
///
/// std140 array element: six 16 B vectors, 96 B.
struct RevoxelizeGroupParams {
    // Group rotation in the canvas's model frame, `(qx, qy, qz, qw)`.
    IRMath::vec4 rotation_ = IRMath::vec4(0.0f, 0.0f, 0.0f, 1.0f);
    // xyz = dest cell → group-centered point: `point = cell + destOffset`
    // (the canvas lattice phase minus the group's translation in the canvas).
    IRMath::vec4 destOffset_ = IRMath::vec4(0.0f, 0.0f, 0.0f, 0.0f);
    // xyz = the group's per-axis half-cell anchor: composed local minus its
    // roundHalfUp cell (-0.5 on even-sized centered axes, 0 on odd). The
    // resample rotates anchored POINTS, never raw lattice cells.
    IRMath::vec4 anchor_ = IRMath::vec4(0.0f, 0.0f, 0.0f, 0.0f);
    // xyz = dest cell of the group's first slot; w = dest cube side.
    IRMath::ivec4 destBase_ = IRMath::ivec4(0, 0, 0, 0);
    // xyz = source occupancy grid min cell; w = the group's first dest slot.
    IRMath::ivec4 srcGridMin_ = IRMath::ivec4(0, 0, 0, 0);
    // xyz = source occupancy grid dims; w = the grid's first word.
    IRMath::ivec4 srcGridDims_ = IRMath::ivec4(0, 0, 0, 0);
};
static_assert(
    sizeof(RevoxelizeGroupParams) == 96,
    "RevoxelizeGroupParams must mirror its std140 GLSL/Metal array element: six "
    "16 B vec4/ivec4 = 96 B."
);

/// Per-frame params for the detached re-voxelize GPU scatter compute. Poses
/// are the only per-frame upload, so upload cost is O(cell groups).
/// Quaternion layout matches `C_LocalTransform`/`IRMath` —
/// `vec4(qx, qy, qz, qw)`, identity `(0,0,0,1)`.
///
/// Two dispatch modes (`dest_.w`):
///   0 — IDENTITY / source path. One thread per LIVE SOURCE voxel; the thread writes
///       `position[slot]` from its
///       resident composed local. The CPU still uploads color + active for these
///       source-indexed slots, so only binding 5 is authored here.
///   1 — INVERSE-RESAMPLE path. One thread per DEST cell of the dispatch's cell
///       groups. Each thread finds its group from its slot, inverse-maps its
///       dest cell into that group's source occupancy+color grid, and on a hit
///       authors `position`/`color`/`active` for the dest slot. Surjective over
///       the dest lattice → hole-free (the forward scatter was not). The CPU
///       skips the color + active uploads in this mode (the GPU fill owns them).
///
/// std140 UBO at `kBufferIndex_RevoxelizeDetachedParams`: three 16 B vectors
/// then `kRevoxelizeGroupsPerDispatch` group elements.
struct RevoxelizeDetachedParams {
    // Mode 0 only: the canvas rotation the source path forward-rotates by.
    IRMath::vec4 canvasRotation_ = IRMath::vec4(0.0f, 0.0f, 0.0f, 1.0f);
    // x = thread count of this dispatch (dest slots in mode 1, live source
    // voxels in mode 0); y = cell groups in `groups_`; z = the dispatch's first
    // dest slot; w = inverse mode (0/1).
    IRMath::ivec4 dest_ = IRMath::ivec4(0, 0, 0, 0);
    // xyz = the canvas lattice phase: a dest cell rasters at `cell + phase`.
    IRMath::vec4 phase_ = IRMath::vec4(0.0f, 0.0f, 0.0f, 0.0f);
    RevoxelizeGroupParams groups_[kRevoxelizeGroupsPerDispatch] = {};
};
static_assert(
    sizeof(RevoxelizeDetachedParams) ==
        48 + kRevoxelizeGroupsPerDispatch * sizeof(RevoxelizeGroupParams),
    "RevoxelizeDetachedParams must mirror its std140 GLSL/Metal UBO block: three "
    "16 B vec4/ivec4 then the group array. A silent reorder or resize would "
    "corrupt the re-voxelize fill's dispatch descriptor with no compile "
    "diagnostic."
);
static_assert(
    offsetof(RevoxelizeDetachedParams, groups_) == 48,
    "RevoxelizeDetachedParams::groups_ must start on the 48 B boundary the "
    "kernels' group array starts on."
);

/// SDF primitive type dispatched to the shapes→trixel compute shader.
/// Canonical definition lives in @ref IRMath::SDF::ShapeType so the math-side
/// SDF helpers (`IRMath::SDF::evaluate`, `boundingHalf`, …) and the renderer
/// stay in lockstep without two parallel enums to keep synchronized.
using ShapeType = IRMath::SDF::ShapeType;

/// Bit-combinable shape flags stored in @c GPUShapeDescriptor::flags. The
/// canonical definition lives in @ref IRMath::SDF::ShapeFlags so the math
/// side and the renderer share one source of truth; the using-declarations
/// below re-export the @c SHAPE_FLAG_* enumerators into @c IRRender so the
/// existing @c IRRender::SHAPE_FLAG_VISIBLE spelling keeps working.
using ShapeFlags = IRMath::SDF::ShapeFlags;
using IRMath::SDF::SHAPE_FLAG_CHECKERBOARD;
using IRMath::SDF::SHAPE_FLAG_DEPTH_COLOR;
using IRMath::SDF::SHAPE_FLAG_FOG_BODY;
using IRMath::SDF::SHAPE_FLAG_FOG_HIDDEN;
using IRMath::SDF::SHAPE_FLAG_FOG_WHOLE_BODY_EXEMPT;
using IRMath::SDF::SHAPE_FLAG_HOLLOW;
using IRMath::SDF::SHAPE_FLAG_MIRROR_X;
using IRMath::SDF::SHAPE_FLAG_MIRROR_Y;
using IRMath::SDF::SHAPE_FLAG_NONE;
using IRMath::SDF::SHAPE_FLAG_VISIBLE;
using IRMath::SDF::SHAPE_FLAG_XRAY_OCCLUDED;

struct GPUShapeDescriptor {
    IRMath::vec4 worldPosition;
    IRMath::vec4 params;
    IRMath::vec4 rotation;
    std::uint32_t shapeType;
    std::uint32_t color;
    std::uint32_t entityId;
    std::uint32_t jointIndex;
    std::uint32_t flags;
    std::uint32_t lodLevel;
    std::uint32_t _padding[2] = {};
};

struct GPUJointTransform {
    IRMath::vec4 rotation;
    IRMath::vec4 translation;
    std::uint32_t parentJointIndex;
    std::uint32_t _padding[3] = {};
};

struct GPUAnimationParams {
    float time;
    float speed;
    float phase;
    float _padding0;
    IRMath::vec4 blend;
};

struct GPUShapesFrameData {
    IRMath::vec2 cameraTrixelOffset;
    IRMath::ivec2 trixelCanvasOffsetZ1;
    IRMath::ivec2 canvasSize;
    int shapeCount;
    // The canvas's analytic caster and shape-aware receiver use the paired
    // cardinal-depth correction. X-ray blending disables both halves.
    int finiteCoverage = 0;
    IRMath::ivec2 voxelRenderOptions;
    IRMath::ivec2 cullIsoMin;
    IRMath::ivec2 cullIsoMax;
    // Z-yaw camera rotation, in radians. Mirrors FrameDataVoxelToCanvas:
    // visualYaw is the canonical continuous angle, rasterYaw is the cardinal
    // multiple of pi/2 nearest visualYaw, residualYaw = visualYaw - rasterYaw.
    // The shapes shader rasterizes at rasterYaw so the SDF surface lands on
    // the same integer voxel lattice as the voxel pool's cardinal-snap raster
    // and applies faceDeform[face] to its sub-pixel offset to recover continuous
    // yaw geometrically.
    float visualYaw = 0.0f;
    float rasterYaw = 0.0f;
    float residualYaw = 0.0f;
    // X dimension of the 2D dispatch grid used by SHAPES_TO_TRIXEL. The shader
    // computes tileIdx = gl_WorkGroupID.x + gl_WorkGroupID.y * tileGridX so
    // the dispatch stays within GL_MAX_COMPUTE_WORK_GROUP_COUNT[0].
    int tileGridX = 1;
    // A value of 1 enables the smooth camera Z-yaw SDF path: full visualYaw
    // queries, continuous center repositioning, and shared world-space x+y+z
    // depth so the SDF composites with the per-axis voxel canvases. A value of
    // 0 keeps the cardinal-snap rasterYaw + faceDeform path. Set per
    // canvas: the rotating main world canvas and entity canvases (whose
    // owner-relative content the composite places at the continuous yaw)
    // turn it on; other canvases keep their faceDeform path. Occupies the first word of
    // the former 8-byte std140 alignment pad before faceDeform (faceDeform stays
    // at offset 80); latticeShapes takes the second word.
    int smoothYawEnabled = 0;
    // A value of 1 makes a density-1 shape a lattice occupant under smooth
    // yaw: the kernel walks the integer lattice with the SDF queried at the
    // continuous yaw and emits the hexagons of the cells the shape covers,
    // anchored on the snapped view cell, instead of the analytical surface
    // that paints a 2x3 diamond at every hit pixel of both parities. Set for
    // entity canvases, whose voxels are lattice cells at every yaw.
    int latticeShapes = 0;
    // Per-face residual-yaw deformation packed column-major: .xy = col0,
    // .zw = col1 of IRMath::faceDeformationMatrix(face, residualYaw).
    // Identity (col0=(1,0), col1=(0,1)) when residualYaw == 0. Indexed by
    // IRMath::kXFace / kYFace / kZFace (0/1/2). std140 vec4 array stride
    // is 16 B so this is 48 B; mirrored as `vec4 faceDeform[3]` in the
    // GLSL/Metal UBO declarations.
    IRMath::vec4 faceDeform[3] = {
        IRMath::vec4(1.0f, 0.0f, 0.0f, 1.0f),
        IRMath::vec4(1.0f, 0.0f, 0.0f, 1.0f),
        IRMath::vec4(1.0f, 0.0f, 0.0f, 1.0f)
    };
    IRMath::vec4 cameraViewRotation = IRMath::vec4(0.0f);
};
static_assert(
    offsetof(GPUShapesFrameData, cameraViewRotation) == 128,
    "Shape spatial view quaternion must append after face deformation"
);
static_assert(
    offsetof(GPUShapesFrameData, faceDeform) == 80,
    "GPUShapesFrameData::faceDeform must align at the 16-byte boundary "
    "GLSL std140 enforces for vec4 arr[3]"
);
static_assert(
    sizeof(GPUShapesFrameData) == 144, "GPUShapesFrameData size must mirror its std140 GLSL block"
);

// One entry per dispatched tile in the batched shapes→trixel pass.
// shapeIndex picks the ShapeDescriptor; tileIsoOrigin is the iso-space
// origin of this tile's 8×8 pixel footprint (already pre-aligned on CPU).
struct ShapeTileDescriptor {
    int shapeIndex = 0;
    int _pad0 = 0;
    IRMath::ivec2 tileIsoOrigin = IRMath::ivec2(0);
};

} // namespace IRRender

#endif /* GPU_SHAPES_H */
