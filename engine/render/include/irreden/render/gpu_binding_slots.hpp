#ifndef GPU_BINDING_SLOTS_H
#define GPU_BINDING_SLOTS_H

#include <cstdint>

namespace IRRender {

/// @{
/// @name GPU buffer binding points
/// **CRITICAL:** These indices are hard-coded in both C++ and GLSL/MSL shaders.
/// A mismatch between C++ and the shader is **silent** — no error, just wrong
/// uniforms / garbage data. When adding or renaming a buffer, update the
/// corresponding @c binding or @c [[buffer(N)]] annotation in the shader as well.
constexpr std::uint32_t kBufferIndex_FrameDataUniform = 0;
constexpr std::uint32_t kBufferIndex_GlobalConstantsGLSL = 1;
constexpr std::uint32_t kBufferIndex_FramebufferFrameDataUniform = 2;
// Slot 2 is a transient alias shared by the screen passes that read it:
// FRAMEBUFFER_TO_SCREEN, FRAMEBUFFER_GLITCH, GUI_CANVAS_TO_SCREEN and
// IMAGE_TO_FRAMEBUFFER each re-assert their own UBO on the slot immediately
// before drawing.
constexpr std::uint32_t kBufferIndex_GuiCanvasToScreenFrameData =
    kBufferIndex_FramebufferFrameDataUniform;
// FRAMEBUFFER_POST_EFFECTS shares the alias the same way: it re-asserts its
// UBO once per enabled frame, before its first draw.
constexpr std::uint32_t kBufferIndex_FramebufferPostEffectsFrameData =
    kBufferIndex_FramebufferFrameDataUniform;
constexpr std::uint32_t kBufferIndex_FramebufferGlitchFrameData =
    kBufferIndex_FramebufferFrameDataUniform;
constexpr std::uint32_t kBufferIndex_ImageToFramebufferFrameData =
    kBufferIndex_FramebufferFrameDataUniform;
constexpr std::uint32_t kBufferIndex_FrameDataUniformIsoTriangles = 3;
// Slot 4 was previously unused; the GPU light-volume seed pass reads
// `LightSourceBuffer` here. Metal caps buffer bindings at 0–30, which
// rules out the 31+ range that would otherwise be a more obvious home
// for this SSBO; future cleanup of the index map can renumber freely.
constexpr std::uint32_t kBufferIndex_LightSourceBuffer = 4;
constexpr std::uint32_t kBufferIndex_SingleVoxelPositions = 5;
constexpr std::uint32_t kBufferIndex_SingleVoxelColors = 6;
constexpr std::uint32_t kBufferIndex_FrameDataVoxelToCanvas = 7;
// Per-pool active-slot bitmask consumed by the visibility-compact compute
// pass (`c_voxel_visibility_compact.{glsl,metal}`). One uint32 per
// `kVoxelActiveMaskBits = 32` voxel slots; bit i mirrors
// `C_VoxelPool::m_voxelColors[i].color_.alpha_ != 0`.
constexpr std::uint32_t kBufferIndex_VoxelActiveMask = 8;
constexpr std::uint32_t kBufferIndex_VoxelSetUnlockedColors = 9;
constexpr std::uint32_t kBufferIndex_FrameDataTrixelToTrixel = 10;
constexpr std::uint32_t kBufferIndex_FontData = 11;
constexpr std::uint32_t kBufferIndex_GlyphDrawCommands = 12;
constexpr std::uint32_t kBufferIndex_VoxelEntityIds = 13;
constexpr std::uint32_t kBufferIndex_HoveredEntityId = 14;
constexpr std::uint32_t kBufferIndex_DebugOverlayData = 15;
// Per-frame params (canvas quat + voxel count) for the detached re-voxelize GPU
// scatter compute. Slot 16 is the available index in the Metal 0–30 range; the
// compute reuses slot 17 (LocalVoxelPositions)
// for its per-pool resident locals SSBO, bound per-canvas before dispatch.
// On Metal, slot 16 ALSO carries the R32I image-atomic scratch
// (kMetalImageAtomicScratchSlot) for the raster kernels that declare it. The
// two never meet in one kernel: the scratch is bound per-kernel via
// metal_pipeline.cpp's functionUsesImageAtomicScratch.
constexpr std::uint32_t kBufferIndex_RevoxelizeDetachedParams = 16;
constexpr std::uint32_t kBufferIndex_LocalVoxelPositions = 17;
// Per-pool source occupancy+color grid for the detached re-voxelize INVERSE
// resample. Each cell has two uints ({colorPacked, materialFlagBone}) and is
// occupied when the alpha byte of colorPacked is non-zero. The inverse-resample
// fill (`c_revoxelize_detached` mode 1)
// binds it here to answer `srcColor(roundHalfUp(R⁻¹·destCell))`. Aliases slot 9
// (the legacy, unused VoxelSetUnlockedColors slot) to stay inside Metal's 0–30
// binding cap; the fill is a standalone dispatch, so nothing else reads slot 9
// while it runs.
constexpr std::uint32_t kBufferIndex_RevoxelizeSourceGrid = kBufferIndex_VoxelSetUnlockedColors;
// Source-face draws borrow the active-mask slot and restore it after use.
constexpr std::uint32_t kBufferIndex_SourceVoxelFaces = kBufferIndex_VoxelActiveMask;
constexpr std::uint32_t kBufferIndex_EntityTransforms = 18;
constexpr std::uint32_t kBufferIndex_UpdateParams = 19;
constexpr std::uint32_t kBufferIndex_ShapeDescriptors = 20;
// SDF-shapes-path scaffolding for future joint deformation (c_shapes_to_trixel_body.glsl,
// slot 21). Not used by the voxel skinning path — voxels use slot 18
// (kBufferIndex_EntityTransforms) for skin matrices and slot 17
// (kBufferIndex_LocalVoxelPositions) for per-voxel bone-slot indices.
constexpr std::uint32_t kBufferIndex_JointTransforms = 21;
constexpr std::uint32_t kBufferIndex_AnimationParams = 22;
// Shape production and shadow receiving borrow the animation slot for
// per-pixel sample owners and restore it after dispatch.
constexpr std::uint32_t kBufferIndex_ShapeSampleOwners = kBufferIndex_AnimationParams;
// Shape and light-volume passes bind their own UBOs to this shared Metal slot.
constexpr std::uint32_t kBufferIndex_ShapesFrameData = 23;
constexpr std::uint32_t kBufferIndex_LightVolumeParams = kBufferIndex_ShapesFrameData;
// Finite fragment lighting borrows the voxel frame slot and restores it after drawing.
constexpr std::uint32_t kBufferIndex_SurfaceLightVolumeParams = kBufferIndex_FrameDataVoxelToCanvas;
constexpr std::uint32_t kBufferIndex_ChunkVisibility = 24;
// The winner census (--count-voxel-winners) borrows the chunk-visibility slot
// for its seen-bit buffer and restores ChunkVisibility after its dispatch.
constexpr std::uint32_t kBufferIndex_VoxelWinnerSeen = kBufferIndex_ChunkVisibility;
constexpr std::uint32_t kBufferIndex_CompactedVoxelIndices = 25;
constexpr std::uint32_t kBufferIndex_IndirectDispatchParams = 26;
// The voxel sun-face count/scan/bake sequence borrows the indirect-params slot
// and restores IndirectDispatchParams before returning.
constexpr std::uint32_t kBufferIndex_SunFaceAdmissionScratch = kBufferIndex_IndirectDispatchParams;
constexpr std::uint32_t kBufferIndex_FrameDataLightingToTrixel = 27;
// Slot 28: feeds only the light-volume propagate shader (voxel-existence
// + SDF-blocker bits). Neither AO nor sun-shadow reads this bitfield SSBO
// (see `kBufferIndex_SunShadowDepthMap` below for the slot-28 alias).
constexpr std::uint32_t kBufferIndex_LightOcclusionGrid = 28;
constexpr std::uint32_t kBufferIndex_FrameDataSun = 29;
constexpr std::uint32_t kBufferIndex_ShapeTileDescriptors = 30;
// Live analytic fog vision circles (FOG_TO_TRIXEL). A tiny per-canvas UBO
// (a handful of vec4 circles + a count) the fog pass reads to mask the scene
// by a smooth, render-resolution vision disc evaluated per pixel from the
// continuous world column — distinct from the voxel-grid fog texture (binding
// 2), which carries only the coarse explored/voxelized memory. Uploaded every
// frame (small, unconditional) so no dirty flag is needed.
//
// ALIASES slot 27 (FrameDataLightingToTrixel): the Metal 0-30 buffer table is
// full, so a new pass must reuse a slot. FOG_TO_TRIXEL is documented to run
// immediately after LIGHTING_TO_TRIXEL (it masks the *lit* canvas), so by the
// time fog dispatches, lighting has finished consuming slot 27 this frame; no
// stage between fog and next-frame lighting reads it, and lighting rebinds 27
// before its own dispatch (the engine's rebind-before-use discipline). Both
// shaders hard-code `27` for this UBO — keep them in lockstep with this alias.
constexpr std::uint32_t kBufferIndex_FogObservers = kBufferIndex_FrameDataLightingToTrixel;
// The main canvas's observer snapshot, read by the fog-composing surface-lit
// framebuffer fragments, which still read lighting at 27. Aliases the slot
// only the TRIXEL_TO_TRIXEL compute reads; TRIXEL_TO_FRAMEBUFFER binds the
// snapshot for its lit draws and restores TrixelToTrixelFrameData after them.
// The same draws sample the fog window at texture unit 8 and the
// line-of-sight field at 9, both above every unit the composite programs use.
constexpr std::uint32_t kBufferIndex_FogSurfaceObservers = kBufferIndex_FrameDataTrixelToTrixel;
constexpr std::uint32_t kFogSurfaceWindowTextureUnit = 8;
constexpr std::uint32_t kFogSurfaceLineOfSightTextureUnit = 9;
// Aliases the light-occlusion-grid slot. The light-volume propagate
// shader reads LightOcclusionGrid; the sun bake writes /
// the sun shadow lookup reads SunShadowDepthMap. TRIXEL_TO_FRAMEBUFFER
// also binds the sun map for analytical-shape and per-axis surface fragments.
// These consumers occupy separate stages and bind their own resource before
// each dispatch or draw; compute scratch must not remain bound for presentation.
constexpr std::uint32_t kBufferIndex_SunShadowDepthMap = kBufferIndex_LightOcclusionGrid;
// RESOLVE_PER_AXIS_SCREEN_DEPTH scatters the three per-axis voxel canvases into
// this scratch SSBO via imageAtomicMin
// (a screen-space front-most iso-depth, main-canvas sized), then blits it
// into the per-axis resolve TEXTURE. The whole resolve runs as its own
// pipeline stage strictly before BAKE_SUN_SHADOW_MAP rebinds slot 28 to the
// SunShadowDepthMap, so the alias is safe — same non-overlapping-stage
// rationale as the LightOcclusionGrid/SunShadowDepthMap alias above. The
// scratch lives on a buffer because Metal has no portable image-atomic
// syntax (see c_voxel_to_trixel_stage_1.metal's distance scratch).
// VOXEL_TO_TRIXEL_STAGE_1 is another transient consumer: it binds its
// winner-election scratch (winnerIds_) here
// for the deterministic color-winner atomicMin, then reads the settled winner
// back. Both the write and the read complete inside that one system's per-axis
// loop, which registers strictly before every slot-28 lighting/occlusion/
// resolve/bake consumer rebinds — same non-overlapping-stage safety, but a
// narrower borrow than the resolve above: it never hands the resource across a
// stage boundary.
// The cardinal winner election is the narrowest transient consumer: for a pool
// whose storeTiesPossible_ flag is set (displaced voxels sharing a rounded cell)
// it binds its own winner buffer (cardinalWinner_) here between the settled
// distance stores and the winner-guarded stage 2, atomicMin-elects the per-cell
// winner, then restores the placeholder — the whole fill/elect/read/restore cycle
// lives inside ONE canvas's tick, upstream of every slot-28 lighting/occlusion/
// resolve/bake consumer. Same non-overlapping-stage safety as the per-axis
// election above; a lattice (unflagged) pool never binds it at all.
constexpr std::uint32_t kBufferIndex_PerAxisResolveScratch = kBufferIndex_LightOcclusionGrid;
// Overflow entries live in PerAxisResolveScratch (slot 28), but
// LIGHTING_TO_TRIXEL's
// overflow-relight dispatch must ALSO sample the sun-depth map — which holds slot
// 28 (kBufferIndex_SunShadowDepthMap) during that stage — so the two cannot share
// it. The relight kernel binds the scratch here instead, aliasing VoxelActiveMask
// (8): a VOXEL_TO_TRIXEL_STAGE_1 input that is dead throughout LIGHTING_TO_TRIXEL
// and rebound by the next frame's stage 1. Same non-overlapping-stage safety as
// the slot-28 aliases; the relight binds it explicitly before its own dispatch.
constexpr std::uint32_t kBufferIndex_OverflowLightingScratch = kBufferIndex_VoxelActiveMask;
// TRIXEL_GLITCH's subject SSBO (header, id -> slot table, per-subject
// records) borrows the active-mask slot too: VOXEL_TO_TRIXEL_STAGE_1 is done
// with it for the frame, and the pass rebinds `VoxelActiveMaskBuffer` there
// after its dispatch, as FOG_TO_TRIXEL's per-axis path does. A storage-table
// slot, so the borrow never shadows a uniform binding on Metal.
constexpr std::uint32_t kBufferIndex_TrixelGlitchSubjects = kBufferIndex_VoxelActiveMask;
// TRIXEL_GLITCH borrows the late-frame lighting slots for its per-axis tile
// worklist. Metal keeps uniform and storage bindings in separate sticky tables,
// then applies storage last, so slots 27 and 29 must clear their storage entries
// before the uniform owners are restored. Slot 28 has a storage owner and is
// restored directly.
constexpr std::uint32_t kBufferIndex_TrixelGlitchTileFlags = kBufferIndex_FrameDataLightingToTrixel;
constexpr std::uint32_t kBufferIndex_TrixelGlitchTileList = kBufferIndex_SunShadowDepthMap;
constexpr std::uint32_t kBufferIndex_TrixelGlitchTileArgs = kBufferIndex_FrameDataSun;
// The per-axis empty-cell pass compacts each canvas's occupied cells into an
// indirect instanced draw, so the scatter rasterizes only non-empty cells instead of sweeping the
// whole worst-case-sized per-axis grid (~12x the cardinal area, mostly empty).
// Aliases slots 25/26: the voxel compaction (VOXEL_TO_TRIXEL_STAGE_1/2) writes
// and consumes them several stages earlier, and SPRITE_TO_SCREEN (the other
// slot-25 consumer) draws after the main framebuffer — same non-overlapping-
// stage rationale as the aliases above. CompactedCells is bound as an SSBO for
// both the compaction write, TRIXEL_GLITCH's transient mark pass and the
// scatter vertex-shader read; CellIndirect is bound as an SSBO for compaction,
// as a dispatch-indirect buffer for the glitch mark, and as the draw-indirect
// buffer for the scatter draw.
constexpr std::uint32_t kBufferIndex_PerAxisCellCompacted = kBufferIndex_CompactedVoxelIndices;
constexpr std::uint32_t kBufferIndex_PerAxisCellIndirect = kBufferIndex_IndirectDispatchParams;
// SPRITE_TO_SCREEN aliases two slots whose prior consumers finish before the
// sprite draw. Safety is enforced by a defensive rebind in
// `SPRITE_TO_SCREEN::bindPipeline()` — both slots are re-asserted to the
// sprite resources immediately before each draw call, displacing any earlier
// occupant. Slot 27 (FrameDataLightingToTrixel) is also used by fog observers;
// slot 25 (CompactedVoxelIndices) is written by
// VOXEL_TO_TRIXEL_STAGE_1 and consumed by STAGE_2. Same Metal 0–30 cap
// rationale as `kBufferIndex_SunShadowDepthMap`.
constexpr std::uint32_t kBufferIndex_SpritesFrameData = kBufferIndex_FrameDataLightingToTrixel;
constexpr std::uint32_t kBufferIndex_SpritesInstances = kBufferIndex_CompactedVoxelIndices;
// GPU particle bindings alias the particle SSBO and UBO onto slots whose other
// consumers run on non-overlapping compute encoders. Both `LightSourceBuffer` (slot 4) and
// `LightVolumeParams` (slot 23) are bound only by the COMPUTE_LIGHT_VOLUME
// stage's seed/propagate dispatches; the particle update and particle render
// passes never run inside that stage's encoder, so the rebind is safe (same
// rationale as `kBufferIndex_SunShadowDepthMap` above). Note: a creation
// that registers BOTH a particle render system and COMPUTE_LIGHT_VOLUME on
// the same canvas must order them so neither dispatch is in flight when the
// other rebinds — the established pipeline order
// (COMPUTE_LIGHT_VOLUME → LIGHTING_TO_TRIXEL → particle render) satisfies
// this.
constexpr std::uint32_t kBufferIndex_GpuParticleData = kBufferIndex_LightSourceBuffer;
constexpr std::uint32_t kBufferIndex_FrameDataGpuParticles = kBufferIndex_LightVolumeParams;
// Stateless particles use a small per-frame UBO (currentTime, emitterCount,
// projection inputs) and a separate
// SSBO holding the emitter descriptor array. Splitting sidesteps the
// observed Metal-side flakiness when nested-struct arrays live in a
// `constant` (UBO) buffer at this size class — the SSBO path uses
// straightforward `device` storage with no implicit layout assumptions.
//
// UBO slot: aliases the long-reserved-but-unused `FrameDataUniform` slot 0.
// The sprite frame UBO cannot share this index because Metal vertex streams
// and vertex-stage buffers occupy the same binding namespace.
// SSBO slot: aliases `kBufferIndex_LightSourceBuffer` (slot 4), already
// shared with `kBufferIndex_GpuParticleData`. Each particle pass rebinds slot 4
// to its own SSBO immediately before dispatch
// (the established trixel pipeline order COMPUTE_LIGHT_VOLUME → particle
// passes guarantees the light volume's seed dispatch finishes before
// either particle pass binds the slot).
constexpr std::uint32_t kBufferIndex_FrameDataStatelessParticles = kBufferIndex_FrameDataUniform;
constexpr std::uint32_t kBufferIndex_StatelessParticleEmitters = kBufferIndex_LightSourceBuffer;
/// @}

} // namespace IRRender

#endif /* GPU_BINDING_SLOTS_H */
