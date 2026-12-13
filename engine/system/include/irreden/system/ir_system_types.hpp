#ifndef IR_SYSTEM_TYPES_H
#define IR_SYSTEM_TYPES_H

#include <irreden/entity/ir_entity_types.hpp>

#include <cstdint>
#include <limits>

using namespace IREntity;

namespace IRSystem {

using SystemId = EntityId;

/// The "no such system" sentinel. Deliberately NOT
/// `IREntity::kNullEntity`: ids are handed out from `SystemManager`'s
/// `m_nextSystemId` counting up from 0, so `0` is the id of the *first*
/// system registered in the process — a real id that `kNullEntity` cannot
/// be told apart from. `max()` is unreachable (the counter would have to
/// exhaust the whole id space to reach it) and fails loudly rather than
/// silently: a sentinel mistakenly used as an index trips `SystemManager`'s
/// `system < m_nextSystemId` range assert — on the params accessors
/// (`getSystemParams` / `setSystemParams`) as well as `replaceSystemBody` —
/// instead of aliasing slot 0. That assert is debug-only (`IR_ASSERT` is
/// stripped under `IR_RELEASE`); in a release build the same misuse is an
/// out-of-bounds access that crashes rather than silently reading the state
/// of a real system.
///
/// C++-side only. `SystemId`s cross into Lua as plain integers, but the Lua
/// miss contract is to raise an error rather than return a sentinel (see
/// `engine/script/CLAUDE.md`), so this value is never bound.
constexpr SystemId kNullSystemId = std::numeric_limits<SystemId>::max();

/// A cadence class. A classed system is dispatched once for each class that is
/// due, over the rows of that class (`docs/design/cadence-classes.md`).
using CadenceClassId = std::uint8_t;
inline constexpr CadenceClassId kCadenceClassCount = 4;
/// Rows with no class tag are in this class. Its cadence is 1 and cannot be
/// changed.
inline constexpr CadenceClassId kDefaultCadenceClass = 0;

enum SystemTickModifiers { SYSTEM_MODIFIER_NONE = 0, SYSTEM_MODIFIER_WITH_ENTITY = 1 };

/// Per-system dispatch policy. `SERIAL` is the default.
///
/// - `SERIAL`        — run the tick on the main thread, one archetype
///                     node at a time (legacy behavior).
/// - `PARALLEL_FOR`  — within each matched archetype node, split the
///                     entity range into chunks of `grainSize` and
///                     dispatch each chunk to a worker via
///                     `IRJob::parallelFor`. `beginTick`/`endTick` and
///                     archetype iteration order still serialize on the
///                     main thread.
/// - `MAIN_THREAD`   — like `SERIAL`, but documents that the system
///                     MUST run on the main thread (Lua-bound side
///                     effects, GPU calls, etc.). Set by the validator
///                     when a tick body uses a not-safe surface.
enum class Concurrency {
    SERIAL = 0,
    PARALLEL_FOR,
    MAIN_THREAD,
};

/// Default chunk size for `Concurrency::PARALLEL_FOR`. A
/// per-system override is accepted via the trailing `int grainSize`
/// parameter to `createSystem` or the optional `static constexpr int
/// kGrainSize` member on a `System<N>` specialization.
inline constexpr int kDefaultGrainSize = 512;

enum SystemEvent {
    BEGIN_TICK,
    TICK,
    END_TICK,
    RELATION_TICK,
    START,
    STOP,
};

enum SystemName {
    NULL_SYSTEM,
    EXAMPLE,

    // Input systems
    INPUT_KEY_MOUSE,
    INPUT_MIDI_MESSAGE_IN,
    MIDI_LUA_DISPATCH,
    OUTPUT_MIDI_MESSAGE_OUT,
    // DEPRECATED — InputManager polls gamepads; drop the registration.
    INPUT_GAMEPAD,
    ENTITY_HOVER_DETECT,
    HITBOX_MOUSE_TEST,
    HITBOX_MOUSE_TEST_GUI,
    SCENE_APPLY,

    // Update systems
    SCREEN_VIEW,
    VELOCITY_3D,
    ACCELERATION_3D,
    GRAVITY_3D,
    GOTO_3D,
    PERIODIC_IDLE,
    PERIODIC_IDLE_POSITION_OFFSET,
    PERIODIC_IDLE_MIDI_TRIGGER,
    PERIODIC_IDLE_NOTE_BURST,
    COLLISION_EVENT_CLEAR,
    COLLISION_NOTE_PLATFORM,
    DISPATCH_LUA_OVERLAP,
    COLLISION_RESPONSE,
    REACTIVE_RETURN_3D,
    CONTACT_MIDI_TRIGGER,
    MIDI_NOTE_SPACING,
    CONTACT_NOTE_BURST,
    CONTACT_TRIGGER_GLOW,
    VELOCITY_DRAG,
    MIDI_DELAY_PROCESS,
    PLANT_GROW,
    PROPAGATE_TRANSFORM,
    AUTO_SPIN_LOCAL_TRANSFORM,
    ANGULAR_VELOCITY_DAMPED,
    ROTATION_TARGET_LOCAL_TRANSFORM,
    // Sim-clock substrate (engine/prefabs/irreden/common/sim_clock.hpp).
    // Order within UPDATE: SIM_CLOCK_ADVANCE first (advances the C_SimClock
    // singleton), then CYCLE_BOUNDARY_DETECT / TIMER_FIRE read the new tick
    // and raise their embedded boundary/fired events; place consumers after.
    // Stopwatches have no system (elapsed is computed on read by IRSim::).
    SIM_CLOCK_ADVANCE,
    CYCLE_BOUNDARY_DETECT,
    TIMER_FIRE,
    PROPAGATE_CHUNK_MEMBERSHIP,
    VOXEL_SQUASH_STRETCH,
    UPDATE_VOXEL_SET_CHILDREN,
    REBUILD_GRID_VOXELS,
    // Twin query arm of REBUILD_GRID_VOXELS for entities WITHOUT
    // C_RotationMode. The component's own header documents absence
    // as implicitly GRID; this arm makes that true for the re-rasterize
    // path too. Register it wherever REBUILD_GRID_VOXELS registers — the
    // two archetypes are disjoint, so neither covers the other's entities.
    REBUILD_GRID_VOXELS_IMPLICIT,
    REBUILD_DETACHED_VOXELS,
    SEED_STAGED_VOXELS,
    PROPAGATE_CANVAS_ROTATION,
    // Posts each hosted canvas part to its host canvas's pool as a cell
    // group. After PROPAGATE_CANVAS_ROTATION, before REBUILD_DETACHED_VOXELS.
    PROPAGATE_CANVAS_PARTS,
    // Entity-canvas residency policy: releases canvases outside the interest
    // region and re-creates them on re-entry, under a live-canvas budget.
    // First in UPDATE, so the transform chain sees the frame's switches.
    CANVAS_RESIDENCY,
    VOXEL_SET_RESHAPER,
    VOXEL_POOL,
    LIFETIME,
    VIDEO_ENCODER,
    MIDI_SEQUENCE_OUT,
    PARTICLE_SPAWNER,
    RHYTHMIC_LAUNCH,
    SPAWN_GLOW,
    ACTION_ANIMATION,
    ANIMATION_COLOR,
    ANIMATION_MOTION_COLOR_SHIFT,
    SPRING_PLATFORM,
    SPRING_COLOR,
    SPRITE_ANIMATION_ADVANCE,
    GIZMO_SCREEN_SPACE_SIZE,
    LOD_UPDATE,
    // Masks DENSE voxel sets outside their LOD band; after LOD_UPDATE, before
    // UPDATE_VOXEL_SET_CHILDREN.
    GATE_VOXEL_SETS_BY_LOD,
    // Spawns and destroys composite prefab parts by LOD band; after LOD_UPDATE.
    PREFAB_LOD_PARTS,
    // World-space neighbour/spatial-query index. Rebuilds the
    // C_SpatialIndex singleton each frame from C_WorldTransform +
    // C_SpatialQueryable entities; a creation places it AFTER
    // PROPAGATE_TRANSFORM (so translations are current) and BEFORE any
    // consumer that calls IRPrefab::Spatial::queryRadius. See
    // engine/prefabs/irreden/spatial/.
    BUILD_SPATIAL_INDEX,

    // Modifier framework — runs at end of UPDATE, before RENDER reads
    // C_ResolvedFields. Order: decay all three vectors (per-entity,
    // global, lambda), then resolve (global / exempt partitioned by
    // C_NoGlobalModifiers via the Exclude<> archetype filter), then
    // lambda escape hatch.
    MODIFIER_DECAY,
    GLOBAL_MODIFIER_DECAY,
    LAMBDA_MODIFIER_DECAY,
    MODIFIER_RESOLVE_GLOBAL,
    MODIFIER_RESOLVE_EXEMPT,
    MODIFIER_RESOLVE_LAMBDA,

    // Render systems
    RENDERING_SCREEN_VIEW,
    RENDERING_TILE_SELECTOR,
    RESOLVE_SUN_DIRECTION,
    // Complete voxel→trixel rasterization for every voxel-pool canvas:
    // compact, stage-1, and stage-2 dispatches run in one per-canvas tick.
    // (The former separate VOXEL_TO_TRIXEL_STAGE_2 system clobbered the
    // shared voxel SSBOs across multi-canvas scenes — see system_voxel_to_trixel.hpp.)
    VOXEL_TO_TRIXEL_STAGE_1,
    TRIXEL_TO_TRIXEL,
    TRIXEL_TO_FRAMEBUFFER_FRAME_DATA,
    TRIXEL_TO_FRAMEBUFFER,
    GUI_TEXT_RENDER,
    TEXT_TO_TRIXEL,
    // Flushes the frame's queued canvas draws (`IRPrefab::CanvasDraw`: text,
    // voxel text, rectangles at a chosen composite depth on any named canvas)
    // and clears the layer canvases it owns. RENDER after TEXT_TO_TRIXEL
    // (whose text resources it borrows) and every other producer of a target
    // canvas, before TRIXEL_GLITCH / TRIXEL_TO_FRAMEBUFFER.
    CANVAS_DRAW,
    FRAMEBUFFER_TO_SCREEN,
    SPRITE_TO_SCREEN,
    // Screen-resolution GUI canvas composite with anti-aliased lattice
    // triangles. Register after SPRITE_TO_SCREEN (or FRAMEBUFFER_TO_SCREEN
    // when there are no sprites) so the GUI sits above everything on screen.
    GUI_CANVAS_TO_SCREEN,
    SCREEN_TEXT,
    DEBUG_OVERLAY,
    RENDERING_VELOCITY_2D_ISO,
    TEXTURE_SCROLL,
    // Per-frame skeletal joint skin-matrix upload.
    // Writes each C_Skeleton joint's skinMatrix into the binding-18
    // EntityTransformBuffer (a contiguous block per skeleton, from the shared
    // budget). MUST run after PROPAGATE_TRANSFORM (joint world transforms
    // current) and BEFORE UPDATE_VOXEL_POSITIONS_GPU (so binding 18 is filled
    // when the prepass skins per-voxel bone slots).
    UPDATE_JOINT_MATRICES,
    UPDATE_VOXEL_POSITIONS_GPU,
    UPDATE_GPU_PARTICLES,
    RENDER_GPU_PARTICLES_TO_TRIXEL,
    RENDER_STATELESS_PARTICLES_TO_TRIXEL,
    SHAPES_TO_TRIXEL,
    BUILD_LIGHT_OCCLUSION_GRID,
    COMPUTE_VOXEL_AO,
    COMPUTE_DISTANCE_HIZ,
    RESOLVE_PER_AXIS_SCREEN_DEPTH,
    BAKE_SUN_SHADOW_MAP,
    COMPUTE_SUN_SHADOW,
    COMPUTE_LIGHT_VOLUME,
    LIGHTING_TO_TRIXEL,
    FOG_SUBJECT_EXEMPT,
    FOG_SUBJECT_EXEMPT_SHAPE,
    FOG_SUBJECT_EXEMPT_CANVAS,
    FOG_SUBJECT_ADOPT,
    FOG_SUBJECT_ADOPT_SHAPE,
    FOG_SUBJECT_ADOPT_CANVAS,
    FOG_REVEAL_EVAL,
    FOG_REVEAL_EVAL_GHOST,
    FOG_LOS_BUILD,
    FOG_REVEAL_EVAL_SHAPE,
    FOG_REVEAL_EVAL_SHAPE_GHOST,
    FOG_REVEAL_EVAL_CANVAS,
    FOG_REVEAL_EVAL_CANVAS_GHOST,
    FOG_TO_TRIXEL,
    CAMERA_MOUSE_PAN,
    CAMERA_MOUSE_ROTATE,
    CAMERA_KEY_DRAG_PAN,
    CAMERA_KEY_DRAG_ROTATE,
    CAMERA_SCROLL_ZOOM,
    AUTO_YAW_ROTATE,
    VOXEL_PICKING,
    DEBUG_CULLING_MINIMAP,
    PERF_STATS_OVERLAY,
    // Player-facing frame-rate HUD: FPS, window-minimum FPS, frame time,
    // dropped frames and a frame-time graph, colour-coded against the fixed
    // frame budget, drawn while the C_PerfHudState singleton is visible.
    // Same placement contract as HELP_OVERLAY.
    PERF_HUD,
    // Registry-driven command help overlay. Renders the registered
    // PRESSED bindings + their descriptions onto the GUI canvas when the
    // C_HelpOverlayState singleton is visible. Register AFTER TEXT_TO_TRIXEL
    // (which clears the GUI canvas and owns the shared text GPU resources)
    // and BEFORE TRIXEL_TO_FRAMEBUFFER.
    HELP_OVERLAY,
    // Settings menu: spawns one widget row per `C_SettingsRegistry`
    // entry while the `C_SettingsMenuState` singleton is open, polls the
    // widgets, and pushes edits back through each setting's setter. Register
    // in INPUT, after the WIDGET_APPLY_* chain that produces the state it
    // reads. Its widgets are drawn by the standard WIDGET_RENDER_* systems.
    SETTINGS_MENU,
    // Actions window: the searchable action list with runtime key assignment
    // (`engine/prefabs/irreden/render/actions_window.hpp`). Register in INPUT,
    // after the WIDGET_APPLY_* chain whose state it polls.
    ACTIONS_WINDOW,
    // Refreshes the badge text of every action-bound widget when an action's
    // chords change. INPUT, anywhere after the widgets are built.
    WIDGET_SYNC_ACTION_HINTS,
    ENTITY_CANVAS_TO_FRAMEBUFFER,
    // Secondary viewports (engine/prefabs/irreden/render/viewport.hpp).
    // SYNC_VIEWPORT_SUBJECTS sits in RENDER before VOXEL_TO_TRIXEL_STAGE_1;
    // VIEWPORT_TO_FRAMEBUFFER after TRIXEL_TO_FRAMEBUFFER and before
    // FRAMEBUFFER_TO_SCREEN.
    SYNC_VIEWPORT_SUBJECTS,
    VIEWPORT_TO_FRAMEBUFFER,
    // Draws the frame's queued framebuffer images
    // (`IRPrefab::CanvasDraw::queueFramebufferImage`) into the main framebuffer
    // at framebuffer-pixel resolution, depth-tested against the composite.
    // RENDER after TRIXEL_TO_FRAMEBUFFER (which clears the framebuffer) and
    // before VIEWPORT_TO_FRAMEBUFFER, the framebuffer debug overlays,
    // FRAMEBUFFER_GLITCH and FRAMEBUFFER_TO_SCREEN.
    IMAGE_TO_FRAMEBUFFER,
    // Period-quantised framebuffer glitch (engine/prefabs/irreden/render/glitch.hpp).
    // RENDER after every main-framebuffer producer (TRIXEL_TO_FRAMEBUFFER,
    // VIEWPORT_TO_FRAMEBUFFER, framebuffer debug overlays) and immediately
    // before FRAMEBUFFER_TO_SCREEN, whose blit it replaces on enabled frames.
    FRAMEBUFFER_GLITCH,
    // Bloom, blur and colour grade over the presented main framebuffer
    // (engine/prefabs/irreden/render/post_effects.hpp). RENDER after
    // FRAMEBUFFER_GLITCH when registered and immediately before
    // FRAMEBUFFER_TO_SCREEN, which presents its output on enabled frames.
    FRAMEBUFFER_POST_EFFECTS,
    // Canvas-space glitch of `C_GlitchSubject` entities
    // (engine/prefabs/irreden/render/glitch_subject.hpp). RENDER after every
    // main-canvas colour producer (FOG_TO_TRIXEL when present) and immediately
    // before TRIXEL_TO_FRAMEBUFFER.
    TRIXEL_GLITCH,
    WIDGET_INPUT,
    WIDGET_LUA_DISPATCH,
    WIDGET_APPLY_SLIDER,
    WIDGET_APPLY_CHECKBOX,
    WIDGET_APPLY_LIST,
    WIDGET_APPLY_DROPDOWN,
    WIDGET_APPLY_RADIO,
    WIDGET_APPLY_TEXT_INPUT,
    WIDGET_APPLY_NUMBER_FIELD,
    WIDGET_APPLY_SCROLL,
    WIDGET_RENDER_PANEL,
    WIDGET_RENDER_LABEL,
    WIDGET_RENDER_BUTTON,
    WIDGET_RENDER_SLIDER,
    WIDGET_RENDER_CHECKBOX,
    WIDGET_RENDER_LIST,
    WIDGET_RENDER_DROPDOWN,
    WIDGET_RENDER_RADIO,
    WIDGET_RENDER_TEXT_INPUT,
    WIDGET_RENDER_NUMBER_FIELD,
    WIDGET_RENDER_SCROLL,
    WIDGET_RENDER_COLOR_SWATCH,
    WIDGET_RENDER_IMAGE,

    // Layout system (F-0.2)
    LAYOUT_COMPUTE,
    WIDGET_INPUT_SPLITTER,
    WIDGET_RENDER_SPLITTER,
    WIDGET_INPUT_PANEL_DRAG,
    WIDGET_RENDER_DOCK_PREVIEW,

    // Editor gizmo interaction (INPUT pipeline; F-0.5 Phase 3).
    // GIZMO_HOVER reads the entity-id GPU readback and toggles
    // C_GizmoHandle::hover_; GIZMO_DRAG drives the drag state machine
    // (press → axis-projected translate / shift-snap rotate / scale).
    GIZMO_HOVER,
    GIZMO_DRAG,

    WIDGET_RENDER_HINTS,

    // Reserved for tests of the registerSystem<> member-on-System<N>
    // helper. Do not use from a creation or prefab system.
    TEST_REGISTER_SYSTEM_A,
    TEST_REGISTER_SYSTEM_B,

    // Reserved for tests of the static-resident matching policy on the
    // registerSystem<> lane. Do not use from a creation or prefab system.
    TEST_STATIC_POSE_WRITER,
    TEST_STATIC_POSE_READER,
    TEST_STATIC_DERIVING,

    // Reserved for tests of the kCadence / kCadenceOffset / kCadenceClassed
    // spec-member detection path. Do not use from a creation or prefab
    // system.
    TEST_CADENCE_CLASSED_SPEC, // declares kCadenceClassed
    TEST_CADENCE_SPEC_MEMBER,  // declares kCadence / kCadenceOffset
    TEST_CADENCE_SPEC_DEFAULT  // declares neither (defaults path)

    // Keep TEST_CADENCE_SPEC_DEFAULT last: the Lua `IRSystem.findSystem`
    // binding range-checks its argument against it. Add new names above the
    // test block.
};

template <typename... RelationComponents> struct RelationParams {
    Relation relation_ = Relation::NONE;

    RelationParams(Relation relation = Relation::NONE)
        : relation_(relation) {}
};

/// Mark archetype components that a system should EXCLUDE from its match,
/// not include. Use as a template parameter to `createSystem<...>`:
///
///     createSystem<
///         C_Modifiers,
///         C_ResolvedFields,
///         Exclude<C_NoGlobalModifiers>
///     >("ModifierResolveGlobal", [](C_Modifiers&, C_ResolvedFields&) { ... });
///
/// The wrapper partitions the pack into includes / excludes at compile
/// time, so dispatch only iterates the include components and the
/// archetype matcher rejects nodes whose type intersects the exclude set
/// (no per-entity branching).
template <typename... Tags> struct Exclude {};

namespace detail {

template <typename...> struct TypeList {};

template <typename T> struct ExtractFromExclude {
    using Included = TypeList<T>;
    using Excluded = TypeList<>;
};
template <typename... Tags> struct ExtractFromExclude<Exclude<Tags...>> {
    using Included = TypeList<>;
    using Excluded = TypeList<Tags...>;
};

template <typename A, typename B> struct ConcatTypeList;
template <typename... A, typename... B> struct ConcatTypeList<TypeList<A...>, TypeList<B...>> {
    using Type = TypeList<A..., B...>;
};

template <typename Acc, typename... Pack> struct PartitionImpl;

template <typename Inc, typename Exc> struct PartitionImpl<TypeList<Inc, Exc>> {
    using Included = Inc;
    using Excluded = Exc;
};

template <typename Inc, typename Exc, typename Head, typename... Tail>
struct PartitionImpl<TypeList<Inc, Exc>, Head, Tail...> {
    using Extract = ExtractFromExclude<Head>;
    using NextInc = typename ConcatTypeList<Inc, typename Extract::Included>::Type;
    using NextExc = typename ConcatTypeList<Exc, typename Extract::Excluded>::Type;
    using Rec = PartitionImpl<TypeList<NextInc, NextExc>, Tail...>;
    using Included = typename Rec::Included;
    using Excluded = typename Rec::Excluded;
};

template <typename... Pack>
using PartitionExcludes = PartitionImpl<TypeList<TypeList<>, TypeList<>>, Pack...>;

} // namespace detail
// // Deduction guide
// template <typename... RelationComponents>
// RelationParams(Relation, void (*)(const RelationComponents&...)) ->
//     RelationParams<void(*)(const RelationComponents&...), RelationComponents...>;

// Acceptable tick function signatures
template <typename FunctionTick, typename... Components>
concept InvocableWithComponents = std::is_invocable_v<FunctionTick, Components &...>;

template <typename FunctionTick, typename... Components>
concept InvocableWithEntityId = std::is_invocable_v<FunctionTick, EntityId &, Components &...>;

// TODO: This doesn't work due to ambiguous parameter packs
// Probably need some sort of type extractor from RelationParams.
// Deferring work for now.
// template <
//     typename FunctionTick,
//     typename... Components,
//     typename... RelationComponents
// >
// concept InvocableWithOptionalRelations = std::is_invocable_v<
//     FunctionTick,
//     Components&...,
//     std::optional<RelationComponents*>...
// >;

template <typename FunctionTick, typename... Components>
concept InvocableWithNodeVectors = std::is_invocable_v<
    FunctionTick,
    const Archetype &,
    std::vector<EntityId> &,
    std::vector<Components> &...>;

template <SystemName system> class System;

} // namespace IRSystem

#endif /* IR_SYSTEM_TYPES_H */
