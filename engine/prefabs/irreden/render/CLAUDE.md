# engine/prefabs/irreden/render/ — canvases, framebuffers, cameras, text

Engine-side state and device drivers: [`engine/render/CLAUDE.md`](../../../render/CLAUDE.md#the-pipeline-one-frame).
Prefab-wide rules: [`engine/prefabs/CLAUDE.md`](../../CLAUDE.md). Rationale: [`docs/design/prefab-render-surface.md`](../../../../docs/design/prefab-render-surface.md).

## Validators

- `python3 scripts/gui-verify.py IRShapeDebug -- --gui-test` — headless GUI assertion table (GPU hover-id parity, help overlay, settings menu, picking).
- `python3 scripts/pivot-verify.py --blocks cursor-latch` — cursor pivot;
  `IRShapeDebug --pivot-verify cursor-latch --cursor-pivot-indicator` captures the marker.
- `scripts/depth-tier-verify.py --only orbitswap --tier 1` — foreground depth
  band (`canvas_stress --only orbitswap` / `--only interpenetrate`).

## GPU resource ownership

- `engine/render`'s `C_TriangleCanvasTextures` and `C_TrixelCanvasFramebuffer`,
  and `C_SpriteSheet`'s atlas, are created in the
  ctor and released by their owner: never `destroyResource` a component-owned handle
  externally or destroy a still-referenced canvas mid-frame. Main-canvas backing
  growth runs before producer pointers are acquired and resizes color, depth,
  entity-id, Hi-Z and optional AO/shadow textures together; `TRIXEL_GLITCH`'s images drop and return lazily. Logical viewport size
  remains independent of this retained physical capacity; see
  [canvas coverage](../../../../docs/design/trixel-canvas-coverage.md).
- New canvas textures allocate through `detail::makeCanvas*Texture`
  (`engine/render`); the format triple has one owner. A
  canvas with no explicit parent renders to the engine's main framebuffer.
- `C_PerAxisTrixelCanvases` rides every voxel-pool canvas inert;
  `VOXEL_TO_TRIXEL_STAGE_1::beginTick` allocates it at non-cardinal camera yaw,
  parks it (resident, `isAllocated()` false) on a cardinal frame and frees it
  `kParkedCardinalFrames` later. Camera-only: detached entities re-voxelize.
  The store is base-resolution, keyed in the one `perAxisStoreFrame_` every reader inverts;
  an absolute-position reader also decodes the sub-cell frac via `perAxisSubCellFrac` (`engine/render/CLAUDE.md`).
- Seed a single-byte GPU sentinel with `IRRender::device()->fillBuffer(...)`,
  a multi-byte one (`kTrixelDistanceMaxDistance`) with an owned self-resetting
  kernel or clear dispatch — never a resource-sized CPU staging vector +
  `subData` (live deviation to migrate when next touched:
  `system_resolve_per_axis_screen_depth.hpp`).

## Ordering contracts

| System(s) | Must sit |
|---|---|
| `CANVAS_RESIDENCY` · fog reveal systems → `PROPAGATE_CANVAS_ROTATION` → `PROPAGATE_CANVAS_PARTS` → `REBUILD_DETACHED_VOXELS` | UPDATE: residency first; reveal publishes held canvas poses after `PROPAGATE_TRANSFORM`, then the canvas chain consumes them |
| `LOD_UPDATE` → `GATE_VOXEL_SETS_BY_LOD` | UPDATE, before `PROPAGATE_TRANSFORM` / `UPDATE_VOXEL_SET_CHILDREN` |
| voxel/shape/canvas `FOG_SUBJECT_EXEMPT_*` → adoption → HIDE/GHOST eval pairs (`FOG_REVEAL_EVAL[_GHOST]`, `FOG_REVEAL_EVAL_SHAPE[_GHOST]`, `FOG_REVEAL_EVAL_CANVAS[_GHOST]`; `revealSystems()`) / `FOG_LOS_BUILD` | UPDATE after `PROPAGATE_TRANSFORM`, before `UPDATE_VOXEL_SET_CHILDREN` in either of its pipelines / RENDER before `FOG_TO_TRIXEL`, its own group (line-of-sight gated circles need it) |
| `BUILD_LIGHT_OCCLUSION_GRID`, GPU transform prepasses, AO, sun-shadow and light-volume stages, `LIGHTING_TO_TRIXEL`, `FOG_TO_TRIXEL` | RENDER, in `kWorldRender` row order; `kCreateEdges` binds create order (`pipeline_suite_registry.hpp`) |
| Unlit voxel and shape geometry | RENDER, in `kUnlitWorld` row order, which is a compile-time-checked subsequence of `kWorldRender`; never combine `unlitWorld()` with `worldRender()` |
| `UPDATE_JOINT_MATRICES` | after `PROPAGATE_TRANSFORM`; skeletons also need `UPDATE_VOXEL_POSITIONS_GPU` |
| `GIZMO_HOVER` → `GIZMO_DRAG` | INPUT |
| `CAMERA_MOUSE_ROTATE` and the other camera controls | RENDER, before `VOXEL_TO_TRIXEL_STAGE_1`, in singleton groups (`MainThread`); nothing writes the camera again before the composite. A pose writer spliced ahead of the composite (a GUI-test cycler) calls `setOverflowRejectionEnabled(false)` ([contract](../../../../docs/design/per-axis-trixel-canvas-rotation.md#overflow-rejection-against-the-cell-path-depth)) |
| `SHAPES_TO_TRIXEL` | RENDER, after `VOXEL_TO_TRIXEL_STAGE_1` when an entity canvas mixes voxels and shapes; the shape rasters in the owner's model frame at the canvas's rendered density, on its half-cell lattice ([contract](../../../../docs/design/mixed-private-canvas-lifecycle.md)) |
| `HITBOX_MOUSE_TEST_GUI` → `WIDGET_INPUT` → `WIDGET_APPLY_*` → `CAMERA_SCROLL_ZOOM` | INPUT; `WIDGET_LUA_DISPATCH` immediately after `WIDGET_INPUT`; the zoom drops the wheel while `C_GuiHoverState` names a hovered widget |
| `TEXT_TO_TRIXEL` → `LAYOUT_COMPUTE` → `WIDGET_RENDER_*` | RENDER, before `TRIXEL_TO_FRAMEBUFFER`; `WIDGET_RENDER_HINTS` follows ordinary renderers and `WIDGET_RENDER_DROPDOWN` stays last |
| `SCREEN_TEXT` · `SCREEN_TEXT_TO_FRAMEBUFFER` | RENDER after `GUI_CANVAS_TO_SCREEN` · after framebuffer producers, before overlays (GUI through the gather); draw `TEXT_TO_TRIXEL`'s queue, restoring the glyph-buffer binding. Unregistered pass: lattice LARGE. |
| `PerfHud::systems()`, `HelpOverlay::systems()`, `SettingsMenu::renderSystems()` / `inputSystems()` | RENDER after `TEXT_TO_TRIXEL`, before the composite (HUD first, so an open help list paints over it) / INPUT. `Widget::renderSystems()` owns `TEXT_TO_TRIXEL`; the settings menu takes the after-text variant |
| `CANVAS_DRAW` · `IMAGE_TO_FRAMEBUFFER` | RENDER after `TEXT_TO_TRIXEL` (its text resources), the widget renderers and every producer of a canvas it targets, before `TRIXEL_GLITCH` / `TRIXEL_TO_FRAMEBUFFER`; `IRPrefab::CanvasDraw` queues text, rects and images onto any named canvas at a composite depth · after `TRIXEL_TO_FRAMEBUFFER`, before every framebuffer overlay and reader; draws `queueFramebufferImage`'s images per framebuffer pixel at the same depths ([contract](../../../../docs/design/canvas-draw-layers.md)) |
| `ENTITY_CANVAS_TO_FRAMEBUFFER` · `FRAMEBUFFER_TO_SCREEN` · `SPRITE_TO_SCREEN` · `GUI_CANVAS_TO_SCREEN` | after `TRIXEL_TO_FRAMEBUFFER`, whose `beginTick` alone publishes the frame's [continuous-zoom sample](../../../../docs/design/continuous-camera-zoom.md) (`IRPrefab::Camera::zoomFrame`); sprites after the main canvas's `FRAMEBUFFER_TO_SCREEN`; the GUI composite last, so the GUI sits above sprites ([display contract](../../../../docs/design/gui-trixel-display.md)) |
| `SYNC_VIEWPORT_SUBJECTS` / `VIEWPORT_TO_FRAMEBUFFER` · `FRAMEBUFFER_GLITCH` → `FRAMEBUFFER_POST_EFFECTS` · `TRIXEL_GLITCH` | RENDER before `VOXEL_TO_TRIXEL_STAGE_1` / after `TRIXEL_TO_FRAMEBUFFER`, before `FRAMEBUFFER_TO_SCREEN` · after every main-framebuffer producer, right before `FRAMEBUFFER_TO_SCREEN` · after every main-canvas colour producer, right before `TRIXEL_TO_FRAMEBUFFER` ([contract](../../../../docs/design/glitch-pass.md)) |

`VOXEL_TO_TRIXEL_STAGE_1` runs compact + stage 1 + stage 2 per canvas in one
tick; never split them. `TEXT_TO_TRIXEL` clears the GUI canvas in `beginTick`
and dispatches glyphs in `kMaxGlyphCommands` chunks (`gui_text_batch.hpp`). Widget renderers
overpaint overlay text: keep widgets clear of the perf-stats overlay (top-right) and the perf HUD.

## Component contracts

- Camera rotation lives in `C_LocalTransform.rotation_`. The compatibility
  path uses ZX yaw/pitch and projects GRID with yaw only. Spatial view uses
  the full quaternion for every world producer; upright orbit angles are
  azimuth/elevation plus explicit roll, with elevation clamped below the poles.
  See the [projection contract](../../../../docs/design/iso-depth-axis-invariant.md).
- Hitbox / hover systems cache the camera at `beginTick` (a mid-frame move
  shows next frame). Per-canvas behaviour (zoom tracking, hover, subdivisions)
  is a `C_TrixelCanvasRenderBehavior` flag, never a branch.
- `C_EntityCanvas` owns `screenLocked_` (overlay opt-out) and `depthPriority_`
  (foreground band, only when `!screenLocked_`), read by `ENTITY_CANVAS_TO_FRAMEBUFFER`
  with no foreign `getComponent`. Per-voxel tiers: `C_VoxelSetNew::changeVoxelPriority`;
  id reads go through `IRRender::decodeCarrierEntityId`. A per-trixel override
  arbitrates only across canvases — use separate detached units.
- A `C_CanvasCamera` canvas is viewed through that camera by every `*_TO_TRIXEL` stage;
  `IRPrefab::Viewport::` owns it and bands at its own zoom, not `C_LodTierOverride` ([design](../../../../docs/design/secondary-viewport.md)).
- `C_ActiveLodLevel` is the singleton `LOD_UPDATE` writes through the camera's `C_LodZoomProfile` (thresholds + hysteresis; viewports inherit it, `lod_zoom_policy.hpp`). A `C_ShapeDescriptor`
  (`SHAPES_TO_TRIXEL`) or `C_VoxelSetNew` (`GATE_VOXEL_SETS_BY_LOD`) draws only
  inside its `[lodMax_ .. lodMin_]` band; disjoint co-located bands swap. A new
  consumer resolves via `IRPrefab::Lod::TierSnapshot`, which honours `C_LodTierOverride`.
- Sprites bypass the trixel pipeline ([`docs/design/sprites.md`](../../../../docs/design/sprites.md)); `C_Sprite::screenPixelSmooth_` (no game-pixel snap) is for the avatar or a camera-locked entity only.
- `C_TextStyle::voxel_.voxelSize_ > 0` draws iso voxel letters with per-face colours through `TEXT_TO_TRIXEL` ([contract](../../../../docs/design/voxel-text.md)).
- Fog subject classes: untagged voxel sets, SDF shapes and world-placed detached
  canvas owners are BODY subjects (one owner/ground-anchor `evalReveal` verdict);
  detached BODY factor + hidden state modulates/skips the whole authored composite.
  `C_FogField` / `C_FogExempt` are explicit and `revealSystems()` is the splice. The voxel and shape subject systems and `GATE_VOXEL_SETS_BY_LOD` are gated for settled static residents (`fog_settled_gate.hpp`): a mutator that changes a verdict input advances `C_CanvasFogOfWar::revision_`, and a subject's own inputs go through the `IRPrefab::Fog::set*` setters, which resettle it.
  EXEMPT uses the matching BODY carrier at factor 255; a detached owner-private
  pool holds the uniform carrier policy so later allocations and whole-record
  seeds inherit the class without a recurring scan.
  Each raster folds its class + factor into id bit 28 + 27:20, and
  `FOG_TO_TRIXEL` paints a BODY pixel at that one factor. [Reveal model](../../../../docs/design/fog-of-war-reveal-model.md)
  owns FIELD / BODY / EXEMPT; [world field](../../../../docs/design/fog-of-war-world-field.md) owns chunked
  storage, per-cell channels, the explored-state policy and clock, persistence and the RG32UI window.
- GPU transforms: a voxel set opts in with `C_VoxelSetNew::gpuTransformSlot_
  != kVoxelTransformStatic` (the default is CPU-direct, dispatch-free). Joints
  share binding 18 — set slots grow up from 0, joint blocks are carved down from
  `kMaxGpuVoxelTransforms`; skeleton and skinned set share one rig-root entity;
  re-painting `C_Voxel::bone_id_` re-stamps via `IRPrefab::JointTransform::seedVoxelBoneSlots`.

## Exposing system public API from the prefab layer

- **Pattern A — direct component access:** the caller holds the entity id.
- **Pattern B — prefab-scoped namespace:** a header here exposes
  `IRPrefab::<Feature>::` free functions owning the entity lookup (`fog_of_war.hpp`,
  `cursor_pivot.hpp`, `help_overlay.hpp`), named clear of `IRRender::`.
- Never add a feature setter/getter to `IRRender::` or a field to `RenderManager`
  (`engine/render/CLAUDE.md` §"What belongs in engine/render/ vs engine/prefabs/irreden/render/").
  Feature visibility is a singleton component (`C_HelpOverlayState`), per
  `.claude/rules/cpp-globals.md`. Registration self-wires (`IRSystem::findSystem`);
  never ask the creation to call a `setFooSystem(id)` after `create()` (§Deprecated).

## Editor interaction

- `IRPrefab::Gizmo::` builders spawn SDF handles (`C_ShapeDescriptor +
  C_GizmoHandle + C_Name`) under a group root; `GIZMO_SCREEN_SPACE_SIZE` (UPDATE)
  holds constant pixel size; `SHAPE_FLAG_XRAY_OCCLUDED` is generic for any overlay.
- The parent passed to `spawnHandle` is the drag anchor: grouped builders move
  the gizmo as a unit, `create*GizmoForAnchor(anchor, viewClearance)` mutates the
  anchor's own `C_LocalTransform`, `kNullEntity` makes a marker drag-inert. A
  positive clearance draws the handles in front of that sphere around the anchor, on the same pixels
  ([contract](../../../../docs/design/prefab-render-surface.md#view-clearance)). Raw-input tools poll `Camera::GestureOwnership` before editing in INPUT; `GIZMO_DRAG` adopts it automatically. Registered navigation reserves the gesture through release; custom bindings and interrupted-edit policy follow the [ownership contract](../../../../docs/design/camera-gesture-ownership.md). `GIZMO_DRAG` locks its iso-depth plane at press.
- `Picking::castVoxelRay(RayCastOptions)`: `ISO_LATTICE` (default) resolves the
  iso column; `SCREEN_PIXEL` resolves the face drawn under the cursor — an edit
  pick uses it, with `shapes_ = false` (a shape hit has no face).
- Cursor orbit anchors on the clicked `SCREEN_PIXEL` surface, else at reference height.
  `CursorPivot::OrbitAnchor` preserves the view, retains focus on release, hides its
  marker, receives pre-destroy notifications, and creates it on main. Both gestures
  share `Camera::setCursorPivotByDefault` (Shift reverses); custom geometry uses
  `setCursorPivotOptions`' resolver; stable crosses need `DEBUG_OVERLAY`.
  [Pivot contract](../../../../docs/design/prefab-render-surface.md#cursor-latched-rotation-pivot)
## Help overlay and settings menu

- Prefer `IRPrefab::Presentation` for the standard player-facing chrome: splice
  its input systems, add `TEXT_TO_TRIXEL`, splice its render systems before the
  present suite, and register its commands. `Options` makes Escape ownership
  and pre-existing widget ownership explicit; `--help-probe` adds the canonical
  scripted acceptance probe only when paired with `--auto-screenshot`.
- Adopt: splice the systems where the ordering table says, then `registerToggleCommand()` (F1 / Escape).
  Nothing probes its dependency. Commands use the registry, About/Code use the staged manifest, and Mouse
  uses registered camera systems. Never default-visible in a reference-gated creation.
- The perf HUD (`IRPrefab::PerfHud::`, F3) adopts the same way: an FPS / frame-time / dropped-frame
  readout coloured against `kFrameTimeBudgetMs`, bottom-right by default (`setCorner`). Registering it enables no
  timing collection, unlike `PERF_STATS_OVERLAY` ([design](../../../../docs/design/prefab-render-surface.md#perf-hud)).
- Escape opens the menu, so an adopting demo drops `IRCommand::CLOSE_WINDOW` via
  `registerStandardKeyboardCommands({.omit_ = {...}})` and gets a QUIT button. Register settings
  (`IRPrefab::Settings::register{Bool,Enum,Float}`) during init; the menu snapshots them at open.
- A QUIT assertion evaluates when close is observed, not on the capture frame.
  System lookup sentinels follow [`engine/system/CLAUDE.md`](../../../system/CLAUDE.md#hot-reload-and-lookup).

## Widget framework

- `IRPrefab::Widget::make<Kind>` builds one entity: `C_Widget` + `C_GuiPosition` + `C_Widget<Kind>`, plus `C_WidgetState` +
  `C_HitBox2DGui` for interactive kinds. `makeHitRegion` is the invisible kind (no `C_Widget<Kind>`, no renderer, never a Tab stop): lay
  it over content drawn elsewhere; like any GUI hitbox it shadows world picks beneath it. `topmostHoveredWidget()` owns hover routing.
  `makeImage` decodes and box-filters its PNG into `C_WidgetImage::texels_` at build / `setImagePath` / `setImageSize`, never in a tick; `WIDGET_RENDER_IMAGE` (after `WIDGET_RENDER_PANEL`) only copies them. Mutate the `C_WidgetTheme` singleton (`widget_theme.hpp::defaultTheme()`) once at init, before building widgets. Opt-in hover
  publication: `makeGuiHoverState()` creates the `C_GuiHoverState` singleton; `hoveredWidget()` reads it.
- Dropdown typeahead, strip, and list scroll geometry have one owner each (the `C_WidgetDropdown` / `C_WidgetList` helpers), and every widget's text placement one (`widget_text_layout.hpp`: renderers queue through it,
  the layout audit `gui_layout_audit.hpp` measures it — declare a deliberate overlay with `setCoversBelow`); `topIndex` is a shown-row ordinal, so use `shownItemAt` for its item; an open strip goes where `stripLayout` puts it (below the header, else above, else the roomier side cut to whole rows; `visibleRows_`, 0 = `kDropdownMaxVisibleRows`) and the wheel scrolls it while hovered. Authored `zOrder_` stays below `kWidgetDropdownOpenZBias`; two open dropdowns are unordered.
  `WIDGET_RENDER_DROPDOWN` paints open strips in `endTick`, after the headers' text dispatch, so a strip covers the headers below it.
- `Widget::setVisible(id, visible)` / `isVisible(id)` (Lua: `IRGui.setVisible` / `isVisible`) hide a widget without changing its position, disabled state, selection, or value. Hidden widgets do not draw, enter the layout audit, take focus, or receive pointer/hotkey actions. Hiding cancels gestures, focus, numeric edits, and open dropdowns; showing does not restore them. Visibility is per widget, so owners apply it to each member of a panel; it does not reflow the dock layout. Use the setter, not direct writes to `C_Widget::visible_`, to clear transient input immediately. Lua callbacks queued before hiding are dropped, except the hover-exit notification.
- The wheel scrolls the hovered list (Lua: `IRGui.makeList`); `setListSelectedIndex` reveals the row only when the index changes, so a caller mirroring its state every frame never fights the wheel.
- Sliders use plain absolute drag, press-time Shift for tenth-scale fine drag, Ctrl for step snapping, thumb double-click to restore the authored default, wheel/Shift-wheel for one/ten steps, and paired track double-click to focus a number field next INPUT frame.
- Radio exclusion (`makeRadio(..., groupId, value)`) runs in `WIDGET_APPLY_RADIO::endTick`; text and number fields edit only while focused (a click, hotkey, or `focus(id)` at the next `WIDGET_INPUT::beginTick`); Enter or a click off widgets commits a number and drops focus, while Escape cancels a number edit;
  focus-visible Tab traversal yields to a command on that press; per-kind keys are slider arrows/Home/End/Delete/Backspace, Space for toggles/dropdowns, and Enter for presses/dropdown selection. Widget hotkeys can focus every kind, and held Alt shows their badges plus the focused widget's ring; `bindAction` makes a control an action's (keyless hotkey, badge = resolved chord, `WIDGET_SYNC_ACTION_HINTS`) and `actions_window.hpp` is the searchable Actions window over free GUI space;
  `C_WidgetScroll` is track + thumb only — the owner positions content from `scrollPos_`.
- [GUI assertions](gui_test_assertions.hpp) distinguish GPU owner-buffer hover from CPU voxel picks.
  Splice the GUI-test cycler before `TRIXEL_TO_FRAMEBUFFER`, whose `beginTick` resets that buffer, and opt it out of overflow rejection (camera row above).
  Lua handlers fire in `WIDGET_LUA_DISPATCH::endTick`:
  [`engine/script/CLAUDE.md`](../../../script/CLAUDE.md#engine-service-bindings).

## Rotation modes

- Rotating hover uses a scatter-only owner attachment, four-word overflow records, and a 32-byte hover record; preserve the [depth-texel resolve contract](../../../../docs/design/per-axis-trixel-canvas-rotation.md#picking-follows-the-depth-tested-owner).
- `GRID` for world-integrated rotation with exact cell aliasing or shadows from
  thin detail; `DETACHED_REVOXELIZE` for cheap smooth SO(3) that still sorts,
  casts and receives; any `DETACHED` mode with `screenLocked_ = true` for a HUD
  / billboard overlay ([depth default](../../../../docs/design/detached-canvas-depth-default.md)). Parts sharing a re-voxelize canvas (`C_CanvasPart`), detach, and canvas budgets (`C_CanvasResidency`): [design](../../../../docs/design/composite-entity-canvases.md).
- `IRPrefab::EntityCanvas::createWithVoxelPool` is the detached-canvas chokepoint:
  unless `screenLocked` it attaches `C_CanvasAOTexture` + `C_TrixelCanvasRenderBehavior`,
  without which the canvas composites raw albedo.
- Composite depth rounds the owner cell for sampled canvases; rigid `SOURCE_FACES` retains authored translation until framebuffer-unit quantization (`effSub × 8`).
  Casting and receiving share that distinction through `C_CanvasLocalRotation::worldGeometryOrigin()` ([coordinate contract](../../../../docs/evidence/rigid-canvas-world-origin/README.md#coordinate-contract)).
  `rawDist` scales by `effSub / renderedSubdivisions_`; size and gather density depend only on camera zoom × world extent
  ([density contract](../../../../docs/design/detached-canvas-density-compensation.md)).
- The sun-shadow bake reads main-canvas-layout depth only (never a foreign
  model-frame texture); a voxel canvas casts the cells it rasterizes.

## GPU stage timing

- Read [the GPU stage timing contract](../../../../docs/design/gpu-stage-timing-cost-model.md) before quoting the overlay; untagged `VOXEL_TO_TRIXEL_STAGE_1` uses `GpuSubStageScope` (`gpu_substage_timing.hpp`). Untagging a system from the
  observer pairs with an `IR_PROFILE_SCOPE("<stageName>")` or its CPU row reads
  0 forever (`IR_PROFILE_FUNCTION` does not feed the histogram).

## Deprecated
| Surface | Replacement |
|---|---|
| `IRPrefab::JointTransform::setSystem(SystemId)` | none — `system()` resolves via `IRSystem::findSystem(UPDATE_JOINT_MATRICES)` |
| `IRPrefab::VoxelTransform::setAllocatorSystem(SystemId)` | none — `allocator()` resolves via `IRSystem::findSystem(UPDATE_VOXEL_POSITIONS_GPU)` |

No-ops kept for out-of-tree creations (engine API removal rule).
