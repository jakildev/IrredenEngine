# engine/render/ — trixel render pipeline

### What belongs in engine/render/ vs engine/prefabs/irreden/render/

- `engine/render/` owns device and pipeline primitives every creation needs,
  the framebuffer, canvas and camera headers among them. Opt-in feature state
  lives in `engine/prefabs/irreden/render/` behind a prefab-scoped API.

### Name identifiers after the rendering effect, not the caller

- System registration, ordering, and tick contracts live in [`engine/system/CLAUDE.md`](../system/CLAUDE.md).
- Current feature-API exceptions are tracked in
  [`.fleet/status/render-api-relocations.md`](../../.fleet/status/render-api-relocations.md); feature PRs do not edit that register.

Commands and validators: [render validators](../../docs/agents/VALIDATION-RENDER.md); per-feature ones in [VALIDATION-RENDER-FEATURES.md](../../docs/agents/VALIDATION-RENDER-FEATURES.md).
Image evidence: [`CODEX.md` § Rendering conversations](../../docs/agents/CODEX.md#rendering-conversations). Changes without a visual effect need no captures.

### The pipeline, one frame

- Pipeline order is INPUT, UPDATE, then RENDER. Within RENDER, geometry writes
  canvas depth/color/id before AO, shadow, and lighting consume them;
  compositing precedes framebuffer output, which precedes screen output; an enabled [glitch pass](../../docs/design/glitch-pass.md) draws the main framebuffer's twin output image, which the screen blit and the recorder then present in place of the composite, and its subject pass rewrites the main canvas colour just before the composite; enabled [post effects](../../docs/design/post-effects.md) (bloom, blur, grade) then draw their own twin from whichever image is presented, and that is presented instead.
- Multiple canvases render in registration order. A canvas's geometry stage must finish before another canvas reads its textures.
- `C_TriangleCanvasTextures::onDestroy()` frees GPU textures. Never destroy a
  canvas while a registered system can still reference its entity.
- `QuadVAO` is registered once during initialization and is required by every `*_to_framebuffer` system; scripts must not destroy it.
- Changing subdivision mode, subdivision count, zoom, or the camera's zoom policy mid-frame can desync visibility and
  raster scale: apply at a frame boundary. Display zoom vs raster density, and the continuous policy's placement: [continuous zoom](../../docs/design/continuous-camera-zoom.md).

## Shaders and backend parity

- GLSL is in `engine/render/src/shaders/`, Metal in `metal/`. A shared `ir_*.glsl` has
  no twin: Metal includes `../ir_X.glsl` after `ir_glsl_dialect.metal`. A program in `generated_metal.json` has no Metal file: the build writes it from the GLSL and the loader prefers `metal/generated/` ([contract](../../docs/design/single-source-shaders.md#generated-metal-source)). Register
  paths in `render/shader_names.hpp`; [naming](../../docs/agents/CODE-CONVENTIONS.md#naming).
- A shader fragment may self-include only a macro-free prerequisite.
  Macro-parameterized fragments remain in each wrapper's explicit ordered
  include list after the wrapper's `#define`s.
- `cmake/run_glsl_reserved_word_check.cmake` rejects GLSL reserved words as
  `.glsl` identifiers (NVIDIA GL fails); rename the `.metal` twin.
- Derive large SSBO word indices at runtime; constant ones cost NVIDIA minutes per cold link.
- The sun record pool (slot 28) is capacity-parametric: GLSL derives the capacity from `FrameDataSun.sunRecordBufferWords` (the bake system publishes the pool's word count with each frame upload; a kernel that addresses the pool binds slot 29 with it), Metal reads the header word at `kSourceFaceCapacityOffset`, and every word from the spill counter on is addressed through the `sourceFace*Index` helpers. The `kSourceFace*Offset` constants describe the default allocation only; a CPU reader takes the bake system's `recordLayout_` ([capacity design](../../docs/design/sun-face-index-capacity.md#record-pool-exhaustion)).
- NVIDIA GL defers a self-fed indirect dispatch; what releases it: `detail::forEachOverflowSortStep`.
- NVIDIA GL blocks the CPU until the GPU drains on a `subData` into a buffer a queued shader wrote, on an indirect dispatch or draw from a buffer a shader wrote this frame, and on a readback of the newest GPU counters. Each goes through a GPU-timeline copy: `IRRender::resetBufferFromSeed` from a constant buffer (`HoveredEntityIdReset`, `overflowCtrlSeed_`, `cellIndirectReset_`), `IRRender::publishIndirectArgs` into an args copy no program binds (`indirectArgsBuf_`, `perAxisIndirectArgsBuf_`, `cellIndirectArgs_`, `overflowSortArgsCopyBuf_`, `overflowDrawArgs_`), and for readbacks a `detail::GpuReadbackRing` slot handed over only once `completedSubmissionSerial()` reaches the serial that encoded its copy (`cullStatsRing_`, `overflowCtrlRing_`); never gate a readback on "N writes ago", since on Metal a frame's writes share one uncommitted command buffer and `getSubData` reads shared storage without waiting.

### Metal compute kernel threadgroup registry

- Every dispatchable `c_*.metal` kernel, excluding `*_body.metal` fragments, and every generated compute program
  needs its real threadgroup size in `threadgroupSizeForFunctionName`.
  `functionUsesImageAtomicScratch` must exactly match kernels whose resolved
  source declares an atomic parameter at `kMetalImageAtomicScratchSlot`.
  Header conventions validate both registries.
- Top-level kernel wrappers are the translation units. Include fragments must
  use the excluded `*_body.metal` or `ir_*.metal` naming forms. Metal shaders compile from source at runtime.

### Metal negates clip `position.y`; GL does not

- Every Metal full-screen or quad vertex stage negates clip-space
  `position.y`; its GLSL twin does not. This is the backend origin adapter.

### Trixel→framebuffer hover: raw texel, no parity shift

- Normal voxel display preserves voxel-face footprints; raw trixel texels are
  a debugging view. Revoxelized private canvases use undilated
  `LOCAL_TRIANGLES` with local parity and row-corrected queries; plain
  detached canvases keep `SOURCE_FACES` via continuous quad drawing. The
  compositor follows the effective producer layout, never depth scaling or
  world position ([local-triangle contract](../../docs/design/detached-local-triangles.md)).
  Lattice agreement cannot certify connected source faces; use the
  [source-face gate](../../docs/design/trixel-face-reconstruction-validation.md).
  General canvas producers keep their rectangular storage contract.
- **Hover identity follows display identity:** the gather gates on
  `floor(displayOrigin) == IRRender::mouseCanvasTexelWorld()` and every read,
  hover entity id included, samples that raw texel; the triangle-lattice
  shift stays out of the hover path. Read the
  [parity-shift design](../../docs/design/trixel-parity-shift-442-investigation.md)
  before changing it; the executor is `IRShapeDebug --gui-test`'s `hover_parity_*` shots.
- Rotating scatter writes an optional `RG32UI` owner attachment; two depth-texel reads resolve its id through the 32-byte hover record ([contract](../../docs/design/per-axis-trixel-canvas-rotation.md#picking-follows-the-depth-tested-owner)).
- **The engine GUI canvas displays as `LOCAL_TRIANGLES`** (render-manager-stamped;
  `RECTANGULAR` at full resolution), hover off. `IRPrefab::GuiCanvas` owns which
  pass composites it: [GUI trixel display](../../docs/design/gui-trixel-display.md).
- No composite key carries face bits while the per-axis scatter draws; a face
  yields its receding edges ([depth key, edge ties](../../docs/design/per-axis-trixel-canvas-rotation.md#composite-depth-key-and-shared-edge-ties)).
- The gather derives its canvas position from the fragment pixel, never an
  interpolated varying; producers place through `placeGatherQuad` ([contract](../../docs/design/trixel-gather-sampling.md)).
- CPU frame-data structs and shader blocks must agree on field order, `std140`
  padding, and binding index; every hard-coded binding has a `kBufferIndex_*` twin.
- Metal buffer indices 0–30 except 21 are occupied. A pass needing another
  buffer must use slot 21 or bind an occupied slot transiently and restore the
  prior binding itself.

## GPU resource contracts

- Metal's submitted and recording resource lifetimes, late join, and input pacing are defined in [Metal frame overlap](../../docs/design/metal-frame-overlap.md).

- `RenderDevice::gpuMemoryStats()` is an observational, backend-dependent
  surface. Metal's `processAllocatedBytes_` is the current allocation owned by
  this process. OpenGL's optional NVX values are device-wide dedicated capacity
  and current availability; they must not be labelled process residency. A zero
  field means that counter is unavailable, not that the allocation is zero.
- `getNamedResource` asserts on a miss; use `getNamedResourceOrNull` only
  when absence is a supported pipeline configuration.
- `ResourceId`s are pooled and reused FIFO: never cache one past its owner's destroy hook.
- Fresh GPU allocations are undefined: prime persistent or coherent
  prior-frame readbacks (statistics rings included) before sampling them.
- Clear trixel distance textures to `kTrixelDistanceMaxDistance`; the separate
  SDF miss sentinel is `kInvalidDepth`. Skipping the clear exposes stale depth.
- On Metal, sampler and image binds share one texture-slot namespace: the
  latest bind of either kind wins and stays resident across dispatches, so
  account for both tables. A resource type in a sticky table untracks itself
  on destruction; destroyed attachments fall back to the default render target.
- Metal R32I image atomics land in scratch storage. For a canvas's own texture,
  call `resolveImageAtomicScratch` after atomic passes and before its first reader,
  having cleared it through `clearTexImage`. A later dispatch consuming a foreign
  canvas's atomic depth resolves it into a main-canvas-layout texture first.
- Metal `Texture2D::clear()` / `subImage2D()` writes are ordered through the
  frame command buffer; a same-frame CPU `getBytes` read still needs an explicit commit and wait.
- Both Metal texture-clear APIs share immutable clear-source buffers. A changed
  pattern replaces the source until queued work drains; unchanged patterns reuse
  it. Encoder timing and R32I scratch mirroring remain caller-specific.

## Camera and raster contracts

### Iso-depth-axis invariant

- The default camera path retains cardinal storage plus continuous yaw.
  Spatial view is opt-in on the camera: GRID stores world faces in a cardinal
  frame and projects finite faces through the full view quaternion; SDFs and
  world reconstruction use the same continuous view basis. Storage depth and
  displayed view depth are distinct. See the
  [projection contract](../../docs/design/iso-depth-axis-invariant.md).
- World-content placement, world-anchored sprites and debug overlays read
  `getEffectiveCameraIso()`; lighting-grid anchoring deliberately uses the raw
  camera offset. The default pivot depth latches once in `beginFrame`; its
  focus point follows the current camera ([camera-pivot contract](../../docs/design/camera-yaw-pivot.md)).

### Voxel face rasterization (which faces a voxel emits)

- Voxel faces follow `visible-face triplet × exposed-face mask`. Only marked
  rotated GRID cells on the non-revoxelized legacy cardinal raster may emit
  opposite-polarity risers and dual faces. Continuous per-axis quads and
  revoxelized detached canvases use the strict triplet; see the
  [face-rasterization model](../../docs/design/voxel-face-rasterization.md)
  and the [detached-face-normal contract](../../docs/design/detached-face-normals.md).
- Continuous-yaw GRID rendering uses three face-local canvases plus a
  forward-scatter composite. The camera-yaw path rasterizes exact finite
  face quads; its overflow lane retains each exposed cardinal-store loser
  the cell-path depth does not hide over its whole footprint, not its origin.
  Its ordering, capacity and occluder rules live in the
  [per-axis design](../../docs/design/per-axis-trixel-canvas-rotation.md).
- A per-axis consumer recovering an absolute world position applies the
  encoded sub-cell fraction: receivers use `perAxisCellToWorld3DSubCell`; the
  sun-shadow cast bridge quantizes in the face-local frame before composing
  the rotated basis. Lattice recovery suits only relative math that cancels the in-plane offset.
- SDF and voxel-pool silhouettes are bit-identical only at effective
  subdivision one; above it SDFs are analytically smooth and voxel pools keep
  the carved lattice silhouette, intentionally. Representation choice, shared
  geometry expectations and profiling workloads:
  [voxel and SDF rendering](../../docs/design/voxel-and-sdf-rendering.md).

### Lighting culling invariants

- Light-occlusion-grid construction visits pool chunks intersecting the local-light
  read domain and never applies `visibleIsoViewport`; this is not a viewport cull.
- Light seeds include off-screen sources whose radius reaches the visible or
  camera-anchored domain. `light-verify` validates boundary clamping and fade.
- Local-light dispatch follows the [reachable-seed domain proof](../../docs/design/light-volume-propagation-domain.md), including both ping-pong exteriors.
- Chunk streaming must include the sun-direction shadow ring. Any world-space
  neighbor sampler also requires a one-chunk resident guard band.

### Sun shadow bake AABB sweep

- With sun shadows on and the bake on canvas depth (not finite face casting), voxel
  bounds include the shadow-feeder sweep; the bake and receiver share `kSunShadowMaxDistance`. Read
  the [coverage design](../../docs/design/sun-shadow-bake-coverage.md) before
  changing the bake kernel or splat controls.
- Cardinal voxel provenance, reconstruction and cascade units: [surface-sampling contract](../../docs/design/surface-shadow-sampling.md#settled-cardinal-voxel-receivers); the presentation receiver's coplanar-neighbour edge rule: [§](../../docs/design/surface-shadow-sampling.md#cardinal-presentation-receivers).

### Gotchas

- **`WindowMode::OFFSCREEN` replaces the swapchain, not the pipeline.** The
  device owns its screen target; higher layers use the default-framebuffer APIs.
  Metal callers read `metalDefaultColorTexture()`, never `metalDrawable()`
  (null throughout this mode). Mode semantics: `engine/window/CLAUDE.md`
  "Window modes".
- Compute grids cap X at `kMaxDispatchGroupsX` and spill into Y; consumers
  flatten both group dimensions consistently.
- Hot compute-kernel mode branches use compile-time specializations of a
  shared source body, not uniform runtime branches. Multi-dispatch cost models
  include backend fixed dispatch cost ([GPU stage timing](../../docs/design/gpu-stage-timing-cost-model.md)).
- GUI canvas size defaults to `mainCanvasSize / guiScale` (`setGuiCanvasFullResolution()`: main-framebuffer resolution).
  `getViewport()` is physical framebuffer pixels; cursors are window points until `windowPointsToFramebufferPx`,
  and a GUI or hitbox hover test compares in `getMousePositionMainFramebuffer()` space, never the output view.

## Deprecated

- `ir_render.hpp` re-exporting `shader_names.hpp`, `shapes_2d.hpp`, `shader.hpp`, `vao.hpp`, `image_data.hpp`:
  include `<irreden/render/ir_render_internal.hpp>` (or the specific header) where you use them. Define `IR_RENDER_STRICT_UMBRELLA` to find dependents; every first-party target defines it. #5537.
- `allocateVoxels`, `deallocateVoxels`, `markVoxelPoolRangeActive`, `markVoxelPoolRangeInactive`, `markVoxelPoolVoxelActive` and `resyncVoxelPoolRangeFromColors`, as `IRRender::` functions and as `RenderManager` members:
  call `IRPrefab::VoxelPool::` `allocate`, `deallocate`, `markRangeActive`, `markRangeInactive`, `markVoxelActive` and `resyncRangeFromColors` (`voxel/voxel_pool_api.hpp`).
  `engine/world/src/render_manager_voxel_pool.cpp` defines the members. Epic #5698.
