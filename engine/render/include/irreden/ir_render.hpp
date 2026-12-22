#ifndef IR_RENDER_H
#define IR_RENDER_H

#include <irreden/render/render_manager.hpp>
#include <irreden/render/render_device.hpp>
#include <irreden/render/ir_render_enums.hpp>
#include <irreden/render/ir_render_types.hpp>
#include <irreden/render/presented_pick.hpp>
#include <irreden/render/rendering_rm.hpp>
#include <irreden/render/async_texture.hpp>
#include <irreden/render/voxel_pool_config.hpp>

// DEPRECATED — use <irreden/render/ir_render_internal.hpp> instead.
// Remove once out-of-tree consumers have had one release to migrate; define
// IR_RENDER_STRICT_UMBRELLA in a build to find what still depends on it.
#ifndef IR_RENDER_STRICT_UMBRELLA
#include <irreden/render/ir_render_internal.hpp>
#endif

namespace IRRender {

/// @cond INTERNAL
extern RenderingResourceManager *g_renderingResourceManager;
RenderingResourceManager &getRenderingResourceManager();

extern RenderManager *g_renderManager;
RenderManager &getRenderManager();
/// @endcond

/// @{
/// @name GPU resource management
/// Type-safe CRUD for GPU resources (shaders, textures, buffers, VAOs, …) managed
/// by the @c RenderingResourceManager pool. Resources are indexed by @c ResourceId
/// and type (@c typeid<T>); named resources support lookup by string key.

/// Allocate a new @c T resource. Returns @c {id, ptr} where @c ptr is valid until
/// @c destroyResource<T>(id) is called.
template <typename T, typename... Args> std::pair<ResourceId, T *> createResource(Args &&...args) {
    return getRenderingResourceManager().create<T>(std::forward<Args>(args)...);
}

/// Allocate a @c T resource and register it under @p name for later lookup via
/// @c getNamedResource<T>.
template <typename T, typename... Args>
std::pair<ResourceId, T *> createNamedResource(const std::string &name, Args &&...args) {
    return getRenderingResourceManager().createNamed<T>(name, std::forward<Args>(args)...);
}

/// Destroy the resource identified by @p resource and return its id to the free list.
template <typename T> void destroyResource(ResourceId resource) {
    getRenderingResourceManager().destroy<T>(resource);
}

/// Return a raw (non-owning) pointer to the resource. Asserts if @p resource is not
/// a live id of type @c T — the returned pointer is never null.
template <typename T> T *getResource(ResourceId resource) {
    return getRenderingResourceManager().get<T>(resource);
}

/// Look up a previously-named resource. **Asserts** if @p resourceName was never
/// registered, and never returns null, so a missing name is a pipeline-configuration
/// error rather than a graceful fallback. Under @c IR_RELEASE the assert compiles out
/// and the miss is UB. Use @c getNamedResourceOrNull for a resource that is genuinely
/// optional.
template <typename T> T *getNamedResource(std::string resourceName) {
    return getRenderingResourceManager().getNamed<T>(resourceName);
}

/// Probe form of @c getNamedResource: returns null — in every build — when
/// @p resourceName was never registered. For callers whose documented behaviour is to
/// no-op when the resource is absent, e.g. a creation that batches GUI text without
/// @c TEXT_TO_TRIXEL in its RENDER pipeline.
template <typename T> T *getNamedResourceOrNull(std::string resourceName) {
    return getRenderingResourceManager().getNamedOrNull<T>(resourceName);
}
/// @}

/// @{
/// @name Voxel pool
/// Allocate / release contiguous spans of voxel component arrays from the named canvas
/// pool. The four spans returned by @c allocateVoxels are co-indexed — element [i] of
/// each span belongs to voxel i — and @c VoxelPoolAllocation::startIndex_ is the offset
/// of those spans inside the pool's underlying voxel arrays. Pass that index back to
/// @c deallocateVoxels (and to @c C_VoxelPool::setEntityIdForRange); never recompute it
/// from `positions.data() - basePtr` against a separately-cached @c C_VoxelPool*, since
/// a canvas archetype mutation can leave such a cache pointing at a different pool.
/// @param size        Number of voxels to allocate.
/// @param canvasName  Canvas pool to allocate from (default @c "main").
// DEPRECATED — use IRPrefab::VoxelPool::allocate instead.
// Remove once the module-layering forwarding window closes.
inline VoxelPoolAllocation allocateVoxels(unsigned int size, std::string canvasName = "main") {
    return getRenderManager().allocateVoxels(size, canvasName);
}

/// Release a previously-allocated voxel span back to the pool. Pass the start index
/// returned by @c allocateVoxels and the same size used to allocate.
// DEPRECATED — use IRPrefab::VoxelPool::deallocate instead.
// Remove once the module-layering forwarding window closes.
inline void deallocateVoxels(size_t startIndex, size_t size, std::string canvasName = "main") {
    getRenderManager().deallocateVoxels(startIndex, size, canvasName);
}

/// Push-at-mutation accessors for the per-slot active-mask owned by
/// @c C_VoxelPool. Callers that wrote into the color span via
/// @c VoxelPoolAllocation must follow up with one of these so the GPU
/// compact shader (`c_voxel_visibility_compact`) sees the same active
/// set as the CPU. See @c engine/prefabs/irreden/voxel/components/component_voxel_pool.hpp
/// "Active-slot mask" for the bit semantics.
// DEPRECATED — use IRPrefab::VoxelPool::markRangeActive instead.
// Remove once the module-layering forwarding window closes.
inline void
markVoxelPoolRangeActive(size_t startIndex, size_t count, std::string canvasName = "main") {
    getRenderManager().markVoxelPoolRangeActive(startIndex, count, canvasName);
}

// DEPRECATED — use IRPrefab::VoxelPool::markRangeInactive instead.
// Remove once the module-layering forwarding window closes.
inline void
markVoxelPoolRangeInactive(size_t startIndex, size_t count, std::string canvasName = "main") {
    getRenderManager().markVoxelPoolRangeInactive(startIndex, count, canvasName);
}

// DEPRECATED — use IRPrefab::VoxelPool::markVoxelActive instead.
// Remove once the module-layering forwarding window closes.
inline void
markVoxelPoolVoxelActive(size_t voxelIndex, bool active, std::string canvasName = "main") {
    getRenderManager().markVoxelPoolVoxelActive(voxelIndex, active, canvasName);
}

// DEPRECATED — use IRPrefab::VoxelPool::resyncRangeFromColors instead.
// Remove once the module-layering forwarding window closes.
inline void
resyncVoxelPoolRangeFromColors(size_t startIndex, size_t count, std::string canvasName = "main") {
    getRenderManager().resyncVoxelPoolRangeFromColors(startIndex, count, canvasName);
}
/// @}

/// @{
/// @name Canvas management
/// Each canvas is an ECS entity that owns three GPU textures (color RGBA8,
/// distance R32I, entity-id RG32UI) and is rendered in registration order.
/// Do not destroy a canvas entity mid-frame — see @c engine/render/CLAUDE.md.

/// Return the entity id of the canvas registered under @p canvasName.
inline IREntity::EntityId getCanvas(std::string canvasName) {
    return getRenderManager().getCanvas(canvasName);
}

/// Create a new canvas entity with a voxel pool of @p voxelPoolSize voxels and a
/// trixel texture of @p trixelSize pixels. Optionally bind it to an existing
/// @p framebuffer entity.
inline IREntity::EntityId createCanvas(
    std::string name,
    ivec3 voxelPoolSize,
    ivec2 trixelSize,
    IREntity::EntityId framebuffer = IREntity::EntityId{}
) {
    return getRenderManager().createCanvas(name, voxelPoolSize, trixelSize, framebuffer);
}

inline bool hasCanvas(const std::string &name) {
    return getRenderManager().hasCanvas(name);
}

/// Register a canvas entity created by a prefab under @p name for `getCanvas`.
inline void registerCanvas(const std::string &name, IREntity::EntityId canvas) {
    getRenderManager().registerCanvas(name, canvas);
}

/// Set the canvas that receives input from @c setActiveCanvas-aware systems
/// (e.g. the paint/draw tools in editor mode).
inline void setActiveCanvas(const std::string &name) {
    getRenderManager().setActiveCanvas(name);
}

inline IREntity::EntityId getActiveCanvasEntity() {
    return getRenderManager().getActiveCanvasEntity();
}
// Null-safe variant `getActiveCanvasEntityOrNull()` lives in
// `<irreden/render/active_canvas.hpp>` — included on demand by callers
// (e.g. C_ShapeDescriptor, C_VoxelSetNew) that need the headless-safe
// snapshot without pulling in the full render surface.
/// @}

/// @{
/// @name GUI-canvas immediate shape draw
/// Rasterize a filled disc / line / rect onto the engine-default "gui" trixel canvas
/// (the same canvas @c IRText draws to), in screen-space trixel coordinates.
/// Immediate-mode: the GUI canvas is cleared every frame by @c TEXT_TO_TRIXEL,
/// so re-issue these each frame from a RENDER-phase system to keep the shape on
/// screen — the same contract the widget render systems follow. No-op when no
/// "gui" canvas exists. Exposed to Lua as @c IRGui.drawDisc / @c IRGui.drawLine
/// through the render bindings.
void drawGuiDisc(ivec2 center, int radius, Color color);
void drawGuiLine(ivec2 from, ivec2 to, Color color);
/// A filled axis-aligned rectangle, clipped to the canvas: one upload per
/// texture (color, distance) for the whole rect, where a line costs one per
/// trixel. Exposed to Lua as @c IRGui.fillRect.
void fillGuiRect(ivec2 pos, ivec2 size, Color color);
/// @}

/// @{
/// @name Camera and viewport queries
/// Camera position and zoom are read by the voxel→trixel shaders every frame.
/// Viewport and scale-factor queries are needed when mapping pixel coordinates
/// to world space.

/// Camera position in isometric 2-D canvas space (trixel units).
vec2 getCameraPosition2DIso();
/// Whether the world renderer uses the camera's full orientation.
bool isSpatialViewEnabled();
/// Unit view-to-world quaternion; legacy world views retain only camera yaw.
vec4 getViewRotation();
/// Geometric world/view mappings, before camera translation, display zoom or
/// voxel-cell raster anchoring. Depth is continuous, in unscaled iso units.
vec2 projectWorldToView(vec3 world);
float viewDepth(vec3 world);
vec3 unprojectView(vec2 iso, float depth);
/// Camera iso offset corrected for the active @ref RotationPivotMode. Producers
/// that position world content relative to the camera should read THIS, not
/// @ref getCameraPosition2DIso, so Z-yaw pivots about the camera focus rather
/// than the world origin. In @c ORIGIN mode it returns exactly
/// @ref getCameraPosition2DIso; in @c CAMERA_CENTER mode at `visualYaw == 0` it
/// returns the raw camera plus the default pivot's view offset, which is zero
/// until a rotation gesture acquires at non-zero yaw.
vec2 getEffectiveCameraIso();
/// Yaw for transporting a pan through the active rotation pivot
/// (@ref cameraPanYawForPivot): the camera yaw for the screen-center default
/// pivot, 0 for an explicit focus or @c ORIGIN mode.
float getCameraPanYaw();
/// Current zoom factor as a 2-D scale (x and y may differ for anisotropic zoom).
/// The display scale every iso <-> screen conversion uses; exactly the value
/// @ref setCameraZoom stored.
vec2 getCameraZoom();
/// Size of one trixel in viewport pixels at the current zoom level. Fractional
/// at a fractional zoom.
vec2 getTriangleStepSizeScreen();
/// Render viewport dimensions in physical framebuffer pixels — the window's
/// framebuffer extent, which under HiDPI is larger than its size in points.
ivec2 getViewport();
/// Integer upscale from the game resolution to the viewport: how many
/// viewport pixels one main-framebuffer pixel covers on screen.
ivec2 getOutputScaleFactor();
/// Convert between logical window points — the unit of the GLFW cursor,
/// @c IRInput::getMousePosition and @c IRInput::injectMouseMove — and the
/// physical framebuffer pixels @ref getViewport is in. Pure scales, so they
/// convert deltas as well as positions. Both return (0, 0) while the window or
/// framebuffer extent is zero.
vec2 windowPointsToFramebufferPx(vec2 windowPoints);
vec2 framebufferPxToWindowPoints(vec2 framebufferPx);
/// Copy a rectangular region from the default framebuffer into @p rgbaData (RGBA8).
/// Returns @c false on GL error. Used by the screenshot system.
bool readDefaultFramebuffer(int x, int y, int width, int height, void *rgbaData);
/// Read and decode the main framebuffer's composite depth at pixel @p px.
/// Coordinates are MAIN FRAMEBUFFER pixels (its resolution-plus-buffer),
/// top-left origin on both backends — NOT window / screenshot pixels; the
/// texel read is @c compositeDepthTextureRow(px.y, height) on both. Returns
/// @c valid_ == false when @p px is outside the framebuffer or no main
/// framebuffer exists yet.
///
/// Costs a full GPU flush (Metal commit+wait, GL glFinish), so it is strictly a
/// debug / on-change primitive — never call it per frame on a hot path. Pure
/// readback: it touches no shader and no render state, so a probed frame is
/// byte-identical at the pixel level. @see IRPrefab::DepthProbe for the
/// diagnostic + regression-guard wrappers built on this.
CompositeDepthSample readbackCompositeDepth(ivec2 px);
/// The main-framebuffer pixel @ref readbackCompositeDepth takes to read the
/// texel the default-pivot latch acquires from (@c framebufferCenterPixel).
/// Every reader of the view-centre depth asks for it here so it cannot drift
/// from the latch. Returns (-1, -1) when no main framebuffer exists yet.
ivec2 getMainFramebufferCenterPixel();
/// Mouse position in the output view: viewport pixels measured from the corner
/// of the quad the main framebuffer is drawn into, so one main-framebuffer
/// pixel spans @ref getOutputScaleFactor of them.
vec2 getMousePositionOutputView();
/// Mouse position in the main framebuffer's own pixels (game resolution plus
/// the extra pixel buffer, top-left origin): the output view with the output
/// upscale divided out. The space GUI-canvas and hitbox hover tests compare in.
vec2 getMousePositionMainFramebuffer();
/// Main-framebuffer pixel (top-left origin, extra pixel buffer included) under
/// the cursor, as the scatter hover resolve reads it.
ivec2 mouseMainFramebufferPixel();
/// Window point a cursor would sit at for @ref mouseMainFramebufferPixel to
/// read @p framebufferPixel; pass a pixel centre (`pixel + 0.5`) to aim inside
/// it. Lets a probe replay the cursor ray of every framebuffer pixel.
vec2 mainFramebufferPixelToWindowPoints(vec2 framebufferPixel);
/// Inverse of the cursor → GUI-canvas-trixel chain that
/// @c getMousePositionMainFramebuffer feeds: maps a point on the GUI canvas
/// back to the cursor position, in window points, that lands on it.
///
/// Exists for headless GUI tests, which must click widgets whose GUI-canvas
/// position is computed at runtime (a centered menu, a list row) and so cannot
/// hardcode a screen coordinate. Returns @c ivec2(0) when the GUI canvas or
/// main framebuffer is missing — not a per-frame call.
ivec2 guiTrixelToScreenPx(vec2 guiTrixel);
/// Native top-left logical window points to GUI trixels, without cursor state.
vec2 windowPointsToGuiTrixel(vec2 windowPoint);
/// Logical game resolution before any output upscaling.
vec2 getGameResolution();
/// Main canvas size in trixels.
vec2 getMainCanvasSizeTrixels();
/// @}

/// @{
/// @name Mouse position (iso space)
/// Multiple iso-space mouse position variants are maintained because the render
/// and update pipelines run at different rates and the camera offset matters.
///
/// The 2D variants convert the displayed cursor to iso units and remove the
/// effective camera offset; they do not undo camera yaw. Cardinal geometry
/// uses the raster frame, while continuous-yaw face scatter projects full yaw.
/// Use @ref mouseWorldPos3DAtIsoDepthExact for a geometric screen ray under
/// either route. The lattice inverse and raw main-canvas texel APIs retain
/// their cardinal storage-frame convention.

/// Mouse position in iso canvas coordinates **as seen on screen** — no camera offset.
/// Use this to align UI overlays to the render output.
vec2 mousePosition2DIsoScreenRender();
/// Mouse position in iso canvas coordinates with camera offset applied.
/// This is projected iso, not unrotated world iso; see the namespace doc above.
vec2 mousePosition2DIsoWorldRender();
/// Integer trixel coordinate of the mouse in the trixel canvas frame, on the
/// triangle lattice: the iso cell's two diagonal-split trixels resolve to
/// distinct indices (`IRMath::pos2DIsoToTriangleIndex`). Matches what the
/// voxel-to-trixel pass wrote, so a CPU-side trixel index here equals the
/// GPU-side trixel index of the voxel under the cursor at any visualYaw.
/// Not the hover path's index — see @ref mouseCanvasTexelWorld.
ivec2 mouseTrixelPositionWorld();
/// Raw canvas texel under the mouse, in the same frame and (effective-
/// subdivision-scaled) units as @ref mouseTrixelPositionWorld but with no
/// triangle-lattice shift: `floor` of the raw canvas coordinate. This is
/// what the trixel→framebuffer gather compares `floor(displayOrigin)`
/// against, so the hovered fragment set is exactly the fragments that
/// display this texel and the id they report is its id (hover identity
/// follows display identity — `docs/design/trixel-parity-shift-442-investigation.md`).
ivec2 mouseCanvasTexelWorld();
/// Canvas-frame iso depth of a world-frame reference point. The world point
/// is rotated by the raster cardinal yaw before returning its exact floating-
/// point component sum.
float canvasIsoDepthOfWorldPos(vec3 worldPos);
/// Mouse position lifted to a 3D world point in the **unrotated world frame**
/// at the given **canvas-frame** iso depth. The picking inverse is
/// `R_z(-rasterYaw) · isoPixelToPos3D · screen`; no screen-space residual
/// rotation participates in the chain.
///
/// @p canvasIsoDepth is iso depth in the **rasterYaw-rotated canvas frame**
/// (= `rotated.x + rotated.y + rotated.z`), NOT in the unrotated world frame
/// (= `world.x + world.y + world.z`). At @c rasterYaw=0 the two coincide;
/// at non-zero @c rasterYaw they differ because the cardinal Z-rotation
/// permutes (x,y) without preserving the sum (e.g. index 1 maps
/// `(x,y,z)→(y,-x,z)`, so `y - x + z ≠ x + y + z` in general). The depth
/// is canvas-frame because @c isoPixelToPos3D recovers a 3D point in the
/// same frame as the iso pixel — the rotated canvas frame.
///
/// To target the iso-depth plane through a known world-frame reference
/// point (e.g. an entity's `C_WorldTransform.translation_`), use
/// @ref canvasIsoDepthOfWorldPos:
/// @code
///   const vec3 worldRef = ...;
///   const float canvasIsoDepth = IRRender::canvasIsoDepthOfWorldPos(worldRef);
///   const vec3 worldClick =
///       IRRender::mouseWorldPos3DAtIsoDepth(canvasIsoDepth);
/// @endcode
///
/// Use this when world-frame coordinates are needed (e.g. spawning an
/// entity at the click location).
vec3 mouseWorldPos3DAtIsoDepth(float canvasIsoDepth);
/// The same depth-plane projection for a retained cursor in GLFW window points.
vec3 windowPointWorldPos3DAtIsoDepth(vec2 windowPoint, float canvasIsoDepth);
/// At a cardinal yaw, inverse of @ref mouseWorldPos3DAtIsoDepth: the window pixel (top-left
/// origin, GLFW cursor convention) that — injected as the mouse position —
/// makes the picking chain read @p worldPos's iso column. Reuses the exact
/// same live camera / canvas / viewport terms as the forward chain (camera
/// zoom, iso offset, main-canvas size, step size, letterbox offset,
/// framebuffer buffer correction), so screen↔world stays consistent across
/// backends and camera state with no hand-tuned constants. The +0.5 iso
/// offset aims at the iso cell centre so the forward chain's `floor()` lands
/// on @p worldPos's integer iso pixel. Because the iso projection is
/// many-to-one along the view ray, @ref IRPrefab::Picking::castVoxelRay
/// returns the front-most active voxel in that column — for the aimed voxel
/// this is exact when nothing occludes it. Scripted GUI-harness input
/// (auto-authoring sessions, alignment probes) is the primary caller.
/// At non-cardinal yaw, projects the visible world point with live yaw;
/// the cardinal lattice inverse does not apply.
ivec2 worldPos3DToMouseScreenPx(vec3 worldPos);
/// Sub-lattice form of @ref mouseWorldPos3DAtIsoDepth: the world point at
/// @p canvasIsoDepth on the view ray through the cursor's exact position, with
/// no snap to the integer iso lattice. Distinct screen pixels give distinct
/// rays, so a caller marching it resolves which face of a voxel the cursor is
/// over. Accounts for where the main canvas displays a rasterized face cell,
/// so the ray passes through the geometry drawn under the cursor to within a
/// subdivided texel at cardinal yaw. Continuous-yaw scatter uses its full
/// geometric projection. The depth plane keeps the same cardinal canvas-frame
/// convention as the lattice form, including during continuous orbit.
vec3 mouseWorldPos3DAtIsoDepthExact(float canvasIsoDepth);
/// World point at @p canvasIsoDepth through the centre of raw main-canvas
/// texel @p texel in its cardinal storage frame. This matches displayed geometry
/// at cardinal yaw; continuous-yaw scatter presents separate face canvases.
/// Lets a cardinal probe compare a cast against the main canvas readback
/// texel by texel, with no cursor involved.
vec3 mainCanvasTexelWorldPos3DAtIsoDepth(ivec2 texel, float canvasIsoDepth);
/// At cardinal yaw, inverse of @ref mouseWorldPos3DAtIsoDepthExact;
/// otherwise the continuous-yaw projection: the window pixel
/// @p worldPos is displayed at, rounded to the nearest pixel. Aim it at a
/// point on a visible surface (a face centre), never at a voxel centre — a
/// voxel centre projects onto the vertex its three camera-facing faces share.
ivec2 worldPos3DToMouseScreenPxExact(vec3 worldPos);
/// Unrounded window-point form of @ref worldPos3DToMouseScreenPxExact for
/// continuous geometry overlays. Follows the displayed projection at every yaw.
vec2 worldPos3DToWindowPointsExact(vec3 worldPos);
/// Inverse of worldPos3DToWindowPointsExact at continuous viewDepth(worldPos).
/// Input uses native top-left logical window points on every backend.
vec3 windowPointsToWorldPos3DAtViewDepth(vec2 windowPoint, float depth);
/// Current raster compositor offset from the continuous geometric projection,
/// in top-down output framebuffer pixels, including the carried zoom phase.
vec2 cameraRasterCorrectionFramebufferPx();
/// Spatial picking inverse: includes the compositor's camera raster offset.
/// Use the continuous inverse above for cursor-anchored zoom and camera math.
vec3 windowPointsToDisplayedWorldPos3DAtViewDepth(vec2 windowPoint, float depth);
/// Newest completed-frame pick and its rendered cursor. The entity is empty
/// when it has died since that frame; stale_ reports a different current
/// input cursor without suppressing a live entity. newestCompletedFrameId_ is
/// read in the same call, so comparing it with frameId_ is race-free.
MouseTrixelPick getMouseTrixelPick();
/// Frame id of the newest completed pick record, including when the test-only
/// fault makes getMouseTrixelPick serve the preceding record. Each call drains
/// completions again, so a pick fetched separately can be older than this on
/// OpenGL; compare against MouseTrixelPick::newestCompletedFrameId_ instead.
std::uint64_t newestCompletedMouseTrixelPickFrameId();
/// GPU-timeline copy of the current hover buffer, tagged with this frame's id
/// and render-time cursor. Called after the final hover writer.
void publishMouseTrixelPick(Buffer *hoverBuffer);
/// Called by a screen pass once its draw is encoded: @p color, the pass's
/// output, is what this RENDER tick presents in place of the main framebuffer's
/// own colour. The last publisher of a tick wins.
void publishPresentedMainColor(const Texture2D *color);
/// The image published on the current RENDER tick, or null when no pass
/// published one and the composite is presented. Call after the screen passes
/// ran this tick.
const Texture2D *presentedMainColorOrNull();
/// Entity id of the voxel under the mouse cursor, read from the entity-id GPU texture.
IREntity::EntityId getEntityIdAtMouseTrixel();
/// @}

/// @{
/// @name Camera setters
/// Set the main camera's uniform zoom, clamped to
/// `[kTrixelCanvasZoomMin, kTrixelCanvasZoomMax]`. Under the default policy
/// the clamped value snaps to the nearest power of two, so @ref getCameraZoom
/// reads the snapped value back. Under the continuous policy
/// (`IRPrefab::Camera::setZoomContinuous`) it is stored as given. Call at a
/// frame boundary.
void setCameraZoom(float zoom);
void setCameraPosition2DIso(vec2 pos);
/// Shift content by a view-space iso delta, preserving camera velocity.
void panCamera(vec2 deltaIso);
/// Set the camera's continuous Z-yaw. Takes @p degrees in degrees (converted
/// to radians internally); non-zero values switch the voxel rasterizer from
/// the cardinal gather path to the per-axis scatter path.
void setCameraVisualYaw(float degrees);
/// @}

/// @{
/// @name Subdivision mode
/// @see SubdivisionMode for NONE / POSITION_ONLY / FULL trade-offs.
/// @see getVoxelRenderEffectiveSubdivisions for the value actually used by shaders.
void setSubdivisionMode(SubdivisionMode mode);
SubdivisionMode getSubdivisionMode();
/// @}

/// @{
/// @name Rotation pivot mode
/// @see RotationPivotMode for the ORIGIN / CAMERA_CENTER trade-off.
/// @see getEffectiveCameraIso for the camera iso offset this setting corrects.
void setRotationPivotMode(RotationPivotMode mode);
RotationPivotMode getRotationPivotMode();
/// Set an explicit world-space point of interest for camera Z-yaw to pivot
/// about. In @c CAMERA_CENTER mode @ref getEffectiveCameraIso keeps this
/// point pinned at its current screen position across a yaw sweep — content
/// there rotates in place, at the point's true depth, instead of arcing about
/// the z=0 world point under screen center. Choosing the focus (cursor under the
/// pointer, the selected entity, a scene centroid, or a depth probe of the
/// screen-center pixel) is a creation-level policy; pass the resolved world
/// point here, typically once per frame. In spatial CAMERA_CENTER mode this
/// preserves the displayed view by moving the raw camera, which also clears
/// its current C_Velocity2DIso through setCameraPosition2DIso.
void setRotationPivotFocus(vec3 focusWorld);
/// Drop the explicit pivot focus. Spatial view retains the previous focus as
/// its default pivot; legacy view returns to the live screen-center pivot.
/// Idempotent.
void clearRotationPivotFocus();
/// Re-seed spatial view's default pivot from the current view center. Capture
/// systems use this after applying an absolute camera pose with no explicit
/// focus so the pose cannot inherit another shot's orbit anchor.
void reseedSpatialDefaultRotationPivotFocus();
/// True when an explicit pivot focus is set (see @ref setRotationPivotFocus).
bool hasRotationPivotFocus();
/// The explicit pivot focus world point. Meaningful only when
/// @ref hasRotationPivotFocus is true.
vec3 getRotationPivotFocus();
/// The focus the DEFAULT pivot (CAMERA_CENTER with no explicit override)
/// rotates about: the SURFACE point that was under the viewport center when
/// the current (or last) rotation gesture started, at the depth it rendered at.
/// Acquired once per gesture by @c RenderManager::updateDefaultRotationPivotFocus
/// and held otherwise; a pan carries it along with the view. Before the first
/// acquisition it is the iso-depth-0 point under the viewport center, and a
/// gesture that starts over background keeps the previous anchor.
/// Meaningful only while @ref hasRotationPivotFocus is false and
/// the mode is @c CAMERA_CENTER. Exposed so a verification harness can assert
/// the derived focus against an analytic ray/surface intersection
/// (`shape_debug --pivot-verify`, `scripts/pivot-verify.py`).
vec3 getDefaultRotationPivotFocus();
/// World z of the horizontal plane the camera is taken to be looking at: the
/// explicit pivot focus's height, the height of the surface the default pivot
/// last acquired (0 before the first acquisition), or 0 in @c ORIGIN mode.
/// A view-centered producer uses it to find the world point at the middle of
/// the screen under any yaw (`IRMath::pos2DIsoToPos3DAtZLevelYawed`).
float getViewReferenceHeight();
/// @}

/// @{
/// @name Subdivision count
/// Set the base subdivision count. In @c FULL mode it is multiplied by zoom;
/// in @c POSITION_ONLY it is used as-is; in @c NONE it is ignored (always 1).
void setVoxelRenderSubdivisions(int subdivisions);
int getVoxelRenderSubdivisions();
/// The actual subdivisions value sent to the shader, accounting for mode and
/// the main camera's zoom. In @c FULL mode the zoom factor rounds to nearest
/// under the snapped zoom policy and up under the continuous one
/// (@ref ZoomDensityRounding).
int getVoxelRenderEffectiveSubdivisions();
/// The subdivisions a canvas viewed at @p zoom rasters at under the current
/// mode and base count, always on the round-to-nearest rule: a secondary
/// viewport's zoom is snapped whatever the main camera's policy is.
int getVoxelRenderEffectiveSubdivisionsForZoom(vec2 zoom);
void zoomMainBackgroundPatternIn();
void zoomMainBackgroundPatternOut();
/// @}

/// @{
/// @name GUI state
/// Scale the GUI canvas. Changing this resizes the GUI canvas entity — do not change
/// mid-frame without understanding the coordinate-mapping consequences.
void setGuiScale(int scale);
int getGuiScale();
/// Opt-in (default off): render the GUI canvas at the native framebuffer pixel
/// resolution so GUI text / widgets are small and crisp instead of coarse. The
/// calling creation owns laying its GUI out for the finer coordinate space;
/// overrides guiScale-based sizing. Call once at init, before building widgets.
void setGuiCanvasFullResolution();
/// Enable / disable the trixel hover highlight (visual ring around the trixel under
/// the cursor). Entity-id detection continues regardless of this flag.
void setHoveredTrixelVisible(bool visible);
bool isHoveredTrixelVisible();
/// @}

/// @{
/// @name Directional sun lighting
/// Unit vector pointing from surfaces toward the sun. Consumed each frame
/// by the @c COMPUTE_SUN_SHADOW pass to ray-march the occupancy grid.
///
/// Irreden's isometric world uses +Z as the downward height axis, so a sun
/// above the ground must have @c dir.z <= 0. Positive Z points below the
/// world and makes top faces shadow themselves instead of casting shadows
/// onto the floor. The setter asserts this convention and normalizes on write
/// so callers can pass any non-zero vector.
void setSunDirection(vec3 dir);
vec3 getSunDirection();
/// Global directional sun intensity used when no ECS DIRECTIONAL light exists.
/// Values below zero are clamped to zero.
void setSunIntensity(float intensity);
float getSunIntensity();
/// Ambient floor for sun face shading. 0 is pure Lambert, 1 is fully ambient.
void setSunAmbient(float ambient);
float getSunAmbient();
/// When false, sun face shading remains active but projected shadows are disabled.
void setSunShadowsEnabled(bool enabled);
bool getSunShadowsEnabled();
/// Exact cardinal world-voxel occlusion, enabled by default. The full current
/// depth pass proves rejection before winner election and color/entity-id writes.
/// Disable to retain the original full election/color dispatch for comparison.
void setVoxelOcclusionCullEnabled(bool enabled);
bool getVoxelOcclusionCullEnabled();
/// Per-voxel Hi-Z refinement, enabled by default while the occlusion cull is on.
/// Disable to isolate the NONE chunk pass; subdivision modes then keep all
/// candidates. Both settings preserve the full current-frame depth prepass.
void setVoxelPerVoxelOcclusionEnabled(bool enabled);
bool getVoxelPerVoxelOcclusionEnabled();
/// When false, ambient occlusion crease darkening is skipped — the AO compute
/// shader short-circuits with a constant 1.0 so the lighting pass treats AO
/// as a no-op. Sun face shading and projected shadows are unaffected.
void setAOEnabled(bool enabled);
bool getAOEnabled();
/// @}

/// @{
/// @name HDR / tonemap / sky term
/// When enabled, the LIGHTING_TO_TRIXEL pass computes in unclamped float
/// precision, applies the sky-term contribution, exposure, and ACES Filmic
/// tonemap before writing back to the canvas. Disabled by default so
/// existing demos produce identical output; enable per-creation for HDR.
void setHDREnabled(bool enabled);
bool getHDREnabled();
/// Exposure multiplier applied before tonemapping. Default 1.0.
/// Values >1 brighten; <1 darken.
void setExposure(float exposure);
float getExposure();
/// Additive sky-hemisphere intensity. Upward-facing surfaces receive
/// @c skyColor * skyIntensity * max(0, -normal.z) * ao; world +Z points down.
void setSkyIntensity(float intensity);
float getSkyIntensity();
/// RGB color of the sky hemisphere contribution.
void setSkyColor(vec3 color);
vec3 getSkyColor();
/// @}

/// @{
/// @name Rendering debug overlay
/// Replaces a pass's color output with a false-color visualization. Lighting
/// modes (AO / LIGHT_LEVEL / SHADOW) swap the artistic composite in
/// @c LIGHTING_TO_TRIXEL; the per-axis modes (PER_AXIS_ID / PER_AXIS_ORIGIN)
/// recolor the per-axis forward-scatter composite and are inert at
/// cardinal yaw. See @c DebugOverlayMode for the per-mode color encoding.
/// Upstream passes keep running so the values rendered are exactly what the
/// normal path would consume.
void setDebugOverlay(DebugOverlayMode mode);
DebugOverlayMode getDebugOverlay();
/// @}

/// @name Depth-color debug mode (scatter path)
/// When on, the per-axis scatter fragment shader evaluates hue from the
/// interpolated face-corner world depth rather than the pre-baked vColor,
/// producing a smooth continuous gradient that matches the SDF twin.
/// @c extent is the bounding half-sum (x+y+z) used to normalize depth to
/// [0,1] across the whole pass. The extent is a single global value on
/// RenderManager — in multi-shape scenes the last setDepthColorDebug call
/// wins and the gradient scale matches only that shape. Intended for
/// single-shape inspection.
void setDepthColorDebug(bool on, float extent);
bool getDepthColorDebugMode();
float getDepthColorDebugExtent();
/// @}

} // namespace IRRender

#endif /* IR_RENDER_H */
