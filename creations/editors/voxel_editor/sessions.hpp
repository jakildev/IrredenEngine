#ifndef IR_VOXEL_EDITOR_SESSIONS_H
#define IR_VOXEL_EDITOR_SESSIONS_H

#include "components_panel.hpp"
#include "recipes_panel.hpp"
#include "session_builder.hpp"
#include "screen_alignment.hpp"
#include "camera_gestures.hpp"
#include "click_orbit.hpp"
#include "palette_workflow.hpp"
#include "array_workflow.hpp"
#include "lod_workflow.hpp"
#include "viewport_scroll_workflow.hpp"
#include "spatial_navigation_session.hpp"
#include "help_text_workflow.hpp"
#include "workspace_controls_workflow.hpp"
#include "region_tools.hpp"
#include "material_tools_workflow.hpp"
#include "shapes_workflow.hpp"
#include "shape_erase_workflow.hpp"
#include "shadow_rotation.hpp"
#include "sculpt_panel.hpp"
#include "hierarchy_panel.hpp"
#include "actions_sessions.hpp"

#include <algorithm>
#include <array>
#include <iterator>
#include <ranges>
#include <span>
#include <string>
#include <vector>

// Registered authoring sessions. Each one is a recipe of editor
// gestures replayed against the live UI by the GUI-test harness; selected at
// run time with `--gui-session <name>`.
//
// `drag_probe` is the mechanism proof: it walks
// the four gestures every entity recipe is built from — single-click place,
// left-drag box fill, the V erase-mode toggle, and a carve click — and asserts
// the live editable set's occupancy after each. The entity sessions (rock,
// mushroom, ant, bird, tree) land on this same spine.
//
// `place_below` is the proof for the I (far-side) place modifier: it builds a
// cantilever and places the one cell underneath its tip, which no plain gesture
// can reach at any camera yaw (docs/design/editor-authoring-friction.md §2g
// F-2g-1). It is the only session that exercises `clickBelow`.
//
// `fill_ghost` proves the fill tool's drag preview: a left drag held across a
// capture draws the ghost on the cells the release then fills, for a one-cell,
// a row and a slab fill on open ground, and no ghost is drawn before the press
// or after the release. It ends on an erase drag over the ground, where the
// ghost shares the voxel depth and never draws through solid cells.
//
// `face_pick` is the proof that the pick resolves the face under the cursor:
// from one free-standing anchor it clicks the -x, the -y and the -z face in
// turn and asserts the three distinct neighbours, once at zoom 2 and once at
// zoom 4. It runs against the full reference scene.
//
// `rock` is the first committed entity: an irregular, no-symmetry,
// single-layer blob. It clears the seeded ground slab down to a small central
// footprint (four erase-mode box drags on the flat plane, before any rock voxel
// exists to occlude the corner aims), then builds three asymmetric layers on that
// footprint and carves two base corners, so the saved `.vxs` is the rock alone.
//
// `mushroom` is the second committed entity: a
// radially-symmetric cap + stem authored with X+Y mirror symmetry, so one
// authored quadrant fills all four. It is the positive-fire regression test for
// mirroring in the editor's edit path (applyMirrors):
// every stem/cap assertion checks a *mirror-created* cell, and a hover probe
// aims at a voxel the recipe never clicked — all of which read empty / wrong if
// mirroring is broken. Two layers (stem default, cap added via K), a hide/show
// visibility pair, and a save→reload round-trip round out the acceptance.
//
// `ant` is the third committed entity and the largest session:
// an X-mirrored body on four named layers with six legs as three mirrored
// pairs, authored at `--scene-size 20 20 20`. It is the first recipe to enable
// the mirror *before* the ground clear, so the silhouette is carved from half
// the erase drags, and the first to walk the layer selection (`[` / `]`).
//
// `tier_scrub` proves per-part LOD bands and the tier scrubber: two parts
// banded {0,1} and {3,4} through the LOD panel's sliders, each read through
// the engine's own DENSE gate while the scrubber pins tier 0, tier 4, a hotkey
// step, and back to the zoom tier (zoom 4 is tier 2, inside neither band).
// The bands then survive a save, clear and reload into the manifest, the
// parts' gate and the sliders.
//
// `part_sizes` proves a per-part size at creation: the NEW GRID SIZE fields set a
// 3x3x8 and a 5x5x1 part in one scene, each seated by its own extent, and both
// extents survive a save, clear and reload. It also holds the two edit tools
// that depend on the editable set's extent to it: the X mirror plane re-seats
// when the selection moves between the two parts, and the scene-sized loft
// tool refuses the 3x3x8 part instead of reading its masks at the wrong stride.
//
// `part_mode_cycle` proves a part made with Ctrl+P is centre-anchored and so
// survives every render mode: GRID, DETACHED, DETACHED_REVOXELIZE and back,
// with the Ctrl+M twin, a radial array, and a save, clear and reload on the
// way. Each step asserts the private-canvas count and the part's mode.
//
// `corner_part_revox_refused` proves the editor keeps a part whose voxels are
// not centred on its translation out of DETACHED_REVOXELIZE. Its part is
// corner-anchored and built in session setup, because no GUI gesture makes
// one. The PART MODE dropdown first takes the part to DETACHED, which shows
// the dropdown clicks land; its DETACHED REVOX row is then refused, the
// Ctrl+M twin previews GRID, and M returns to GRID.
//
// `part_gizmo_reach` proves a selected part's gizmo takes a click after
// content is authored at the part's pivot. It bakes a blob into the centre of
// a Ctrl+P part and only then drags the X arrow; drags it again after a
// quarter turn of the camera, where a clearance taken along a fixed world
// direction would leave the arrow's pixels; and drags the Z arrow of a radial
// copy turned about Z, where one applied in the part's own frame would.
//
// `part_ring_turn` proves each ring of a selected part's rotate gizmo turns the
// part about that ring's own axis. It drags the X, Y and Z rings in turn, each
// on a fresh Ctrl+P part, and asserts the part's rotation is a turn about that
// axis alone; the three turns are asserted again together at the end.
//
// `parts_scroll` proves the PARTS list reaches every part once an array makes
// more parts than the list has rows: the array's selection is scrolled into
// view, the wheel walks the list to either end, and a row click there selects
// the first and the last part. No Tab is sent. Its last segment wheels over
// the scene, which zooms the camera, so nothing can follow it.
//
// `module_loaded` proves the `--module <dir>` seam against whatever module is
// loaded: its expectations come from `<dir>/session_expect.lua` (resolved into
// a ModuleSessionSpec in session_checks/), so no module content is named here. It
// reads the registry enumeration and the docked panels (each must draw a
// label with the expected text, whatever else it draws), then applies one recipe
// through the RECIPES panel and undoes it.
//
// `component_attach` proves the COMPONENTS panel and the manifest's
// `components` round trip, again naming no module content: the component, the
// field, the value typed and the field's default come from the same sidecar.
// It attaches the component to part 0, types the value into the field, saves,
// clears, reloads, and reads the field back from the reloaded entity.
//
// `component_field_page` is the same round trip on the sidecar's
// `componentFieldPage`: a field past the first page of the field area, which
// only the pager reaches.
//
// `component_field_key` is the same round trip on the sidecar's
// `componentFieldKey`: a field whose name is not a Lua identifier, which the
// record's table constructor and the manifest must spell as a bracketed key.
//
// `composite_proof` authors the reference composite entity from the loaded
// module and the entity-scene tools: nine parts of one extent under a
// geometry-free root. The stem and the frame are module recipes named by the
// sidecar's `compositeProof`, the blob is a baked sphere, and the frame is
// banded to the fine tiers, given the engine's C_AutoSpin, and arrayed six
// times with a 60 degree turn a copy, so every copy carries its band and its
// spin. It saves, clears and reloads the scene, and
// `scripts/author-entity.py --prefab composite_proof` commits the result.
namespace IRVoxelEditor {
bool evaluateChordOverlayRows(const void *, std::string &actual);
}

namespace IRVoxelEditor::Session {

enum class Id {
    NONE,
    DRAG_PROBE,
    PLACE_BELOW,
    FILL_GHOST,
    FACE_PICK,
    SCREEN_ALIGNMENT,
    CAMERA_GESTURES,
    CLICK_ORBIT,
    PALETTE_WORKFLOW,
    ARRAY_WORKFLOW,
    LOD_WORKFLOW,
    VIEWPORT_SCROLL,
    SPATIAL_NAVIGATION,
    REGION_TOOLS,
    MATERIAL_TOOLS,
    SHAPES_WORKFLOW,
    SHAPES_ERASE,
    WORKSPACE_CONTROLS,
    WORKSPACE_RESTORE,
    HELP_TEXT,
    SHADOW_ROTATION,
    ROCK,
    MUSHROOM,
    ANT,
    BIRD,
    TREE,
    PARTS_ROUNDTRIP,
    REMOVE_PART,
    UNDO_HISTORY,
    ANIMATION_BOUNDARY,
    SCULPT_WORKFLOW,
    SCULPT_SINGLE_SAVE,
    DOCUMENT_WORKFLOW,
    LOCAL_CANVAS,
    MOTION_PREVIEW,
    WORKAREA_FOCUS,
    HIERARCHY_WORKFLOW,
    TIER_SCRUB,
    RADIAL_ARRAY,
    LINEAR_ARRAY,
    NWAY_SYMMETRY,
    MODE_PREVIEW,
    MODE_PREVIEW_SHOTS,
    TEXT_INPUT_COMMAND_CAPTURE,
    ACTIONS_WORKFLOW,
    ACTIONS_RESTART,
    PART_SIZES,
    PART_GIZMO_REACH,
    PART_RING_TURN,
    PARTS_SCROLL,
    PART_MODE_CYCLE,
    CORNER_PART_REVOX_REFUSED,
    MODULE_LOADED,
    COMPONENT_ATTACH,
    COMPONENT_FIELD_PAGE,
    COMPONENT_FIELD_KEY,
    COMPOSITE_PROOF,
    COUNT,
    MODULE,
};

struct DocumentWorkflowCheck {
    const char *name_;
    bool dirty_;
    bool pending_;
    bool overwrite_;
    bool error_;
    bool occupied_;
    const char *jointName_ = nullptr;
    bool entityMode_ = false;
    bool animationControlsDisabled_ = false;
    bool checkAnimationControls_ = false;
};
bool evaluateDocumentWorkflowCheck(const void *context, std::string &actual);

struct AnimationBoundaryCheck {
    int frames_;
    int active_;
    bool playing_;
    bool entityMode_;
    bool cameraStationary_;
};

bool evaluateAnimationBoundaryCheck(const void *context, std::string &actual);
bool evaluateWorkspaceCheck(const void *context, std::string &actual);
bool evaluatePanelTitlesNative(const void *context, std::string &actual);
struct WorkareaFocusCheck {
    bool local_;
    bool turned_;
};
bool evaluateWorkareaFocusCheck(const void *context, std::string &actual);

struct MotionPreviewCheck {
    bool active_;
    int minTick_;
    int maxTick_;
    bool saved_;
    bool playing_ = false;
    bool checkFraming_ = false;
};
bool evaluateMotionPreviewCheck(const void *context, std::string &actual);

struct LocalCanvasCheck {
    bool editing_;
    bool occupied_;
};
bool evaluateLocalCanvasCheck(const void *context, std::string &actual);
inline IRComponents::C_LocalTransform localCanvasParentTransform() {
    IRComponents::C_LocalTransform transform{IRMath::vec3(12, 0, 0)};
    transform.rotation_ = IRMath::quatAxisAngle(IRMath::vec3(1, 0, 0), 0.35f);
    transform.scale_ = IRMath::vec3(1.5f);
    return transform;
}
inline IRComponents::C_LocalTransform localCanvasChildTransform() {
    IRComponents::C_LocalTransform transform{IRMath::vec3(3, 1, 0)};
    transform.rotation_ = IRMath::quatAxisAngle(IRMath::vec3(0, 1, 0), 0.4f);
    transform.scale_ = IRMath::vec3(0.8f);
    return transform;
}

struct NamedId {
    const char *name_;
    Id id_;
};

inline constexpr std::array kNamedIds{
    NamedId{"none", Id::NONE},
    NamedId{"drag_probe", Id::DRAG_PROBE},
    NamedId{"place_below", Id::PLACE_BELOW},
    NamedId{"fill_ghost", Id::FILL_GHOST},
    NamedId{"face_pick", Id::FACE_PICK},
    NamedId{"screen_alignment", Id::SCREEN_ALIGNMENT},
    NamedId{"camera_gestures", Id::CAMERA_GESTURES},
    NamedId{"click_orbit", Id::CLICK_ORBIT},
    NamedId{"viewport_scroll", Id::VIEWPORT_SCROLL},
    NamedId{"spatial_navigation", Id::SPATIAL_NAVIGATION},
    NamedId{"palette_workflow", Id::PALETTE_WORKFLOW},
    NamedId{"array_workflow", Id::ARRAY_WORKFLOW},
    NamedId{"lod_workflow", Id::LOD_WORKFLOW},
    NamedId{"region_tools", Id::REGION_TOOLS},
    NamedId{"material_tools", Id::MATERIAL_TOOLS},
    NamedId{"shapes_workflow", Id::SHAPES_WORKFLOW},
    NamedId{"shapes_erase", Id::SHAPES_ERASE},
    NamedId{"workspace_controls", Id::WORKSPACE_CONTROLS},
    NamedId{"workspace_restore", Id::WORKSPACE_RESTORE},
    NamedId{"help_text", Id::HELP_TEXT},
    NamedId{"shadow_rotation", Id::SHADOW_ROTATION},
    NamedId{"rock", Id::ROCK},
    NamedId{"mushroom", Id::MUSHROOM},
    NamedId{"ant", Id::ANT},
    NamedId{"bird", Id::BIRD},
    NamedId{"tree", Id::TREE},
    NamedId{"parts_roundtrip", Id::PARTS_ROUNDTRIP},
    NamedId{"remove_part", Id::REMOVE_PART},
    NamedId{"undo_history", Id::UNDO_HISTORY},
    NamedId{"animation_boundary", Id::ANIMATION_BOUNDARY},
    NamedId{"sculpt_workflow", Id::SCULPT_WORKFLOW},
    NamedId{"sculpt_single_save", Id::SCULPT_SINGLE_SAVE},
    NamedId{"document_workflow", Id::DOCUMENT_WORKFLOW},
    NamedId{"local_canvas", Id::LOCAL_CANVAS},
    NamedId{"motion_preview", Id::MOTION_PREVIEW},
    NamedId{"workarea_focus", Id::WORKAREA_FOCUS},
    NamedId{"hierarchy_workflow", Id::HIERARCHY_WORKFLOW},
    NamedId{"tier_scrub", Id::TIER_SCRUB},
    NamedId{"radial_array", Id::RADIAL_ARRAY},
    NamedId{"linear_array", Id::LINEAR_ARRAY},
    NamedId{"nway_symmetry", Id::NWAY_SYMMETRY},
    NamedId{"mode_preview", Id::MODE_PREVIEW},
    NamedId{"mode_preview_shots", Id::MODE_PREVIEW_SHOTS},
    NamedId{"text_input_command_capture", Id::TEXT_INPUT_COMMAND_CAPTURE},
    NamedId{"actions_workflow", Id::ACTIONS_WORKFLOW},
    NamedId{"actions_restart", Id::ACTIONS_RESTART},
    NamedId{"part_sizes", Id::PART_SIZES},
    NamedId{"part_gizmo_reach", Id::PART_GIZMO_REACH},
    NamedId{"part_ring_turn", Id::PART_RING_TURN},
    NamedId{"parts_scroll", Id::PARTS_SCROLL},
    NamedId{"part_mode_cycle", Id::PART_MODE_CYCLE},
    NamedId{"corner_part_revox_refused", Id::CORNER_PART_REVOX_REFUSED},
    NamedId{"module_loaded", Id::MODULE_LOADED},
    NamedId{"component_attach", Id::COMPONENT_ATTACH},
    NamedId{"component_field_page", Id::COMPONENT_FIELD_PAGE},
    NamedId{"component_field_key", Id::COMPONENT_FIELD_KEY},
    NamedId{"composite_proof", Id::COMPOSITE_PROOF},
};

static_assert(kNamedIds.size() == static_cast<std::size_t>(Id::COUNT));
static_assert([] {
    for (std::size_t id = 0; id < kNamedIds.size(); ++id) {
        std::size_t matches = 0;
        for (const NamedId &named : kNamedIds) {
            if (named.id_ == static_cast<Id>(id))
                ++matches;
        }
        if (matches != 1)
            return false;
    }
    return true;
}());

inline constexpr auto kNames = [] {
    std::array<const char *, kNamedIds.size()> names{};
    for (std::size_t i = 0; i < kNamedIds.size(); ++i)
        names[i] = kNamedIds[i].name_;
    return names;
}();

inline std::span<const char *const> names() {
    return kNames;
}

inline Id idFromName(const std::string &name) {
    const auto it = std::ranges::find(kNamedIds, name, &NamedId::name_);
    return it != kNamedIds.end() ? it->id_ : Id::NONE;
}

constexpr bool usesComponentSpec(Id id) {
    return id == Id::REMOVE_PART || id == Id::COMPONENT_ATTACH || id == Id::COMPONENT_FIELD_PAGE ||
           id == Id::COMPONENT_FIELD_KEY;
}

// What module_loaded asserts, resolved in session_checks/ from the loaded module and
// its session_expect.lua. Cells are set-local, already evaluated through the
// recipe — a recipe is pure, so the prediction is the cells Apply will write.
struct ModuleSessionSpec {
    struct Component {
        std::string name_;
        int fieldCount_ = 0;
    };
    struct Panel {
        std::string name_;
        std::string label_;
    };
    struct ParamValue {
        std::string name_;
        float value_ = 0.0f;
    };
    std::vector<Component> components_;
    std::vector<Panel> panels_;
    std::string recipe_;
    std::vector<ParamValue> values_;
    // The recipe's cells at the session's values.
    std::vector<IRMath::ivec3> appliedCells_;
    // Cells the recipe writes at its default values but not at the session's:
    // empty after Apply only if the slider drags reached the recipe.
    std::vector<IRMath::ivec3> defaultOnlyCells_;
    // Spec problems (no --module, a bad session_expect.lua), reported as
    // recipe errors.
    std::vector<std::string> errors_;
};

// What a component session does, resolved in session_checks/ from the loaded module
// and the session's session_expect.lua entry.
struct ComponentAttachSpec {
    std::string session_;
    std::string component_;
    std::string field_;
    // What the session types, the value it must read back, and the value the
    // field holds right after ATTACH (which the read-back must not be).
    std::string typedText_;
    ComponentFieldValue value_;
    ComponentFieldValue default_;
    std::vector<std::string> errors_;
};

// Extent of every composite_proof part. Odd in X and Y, so the box centre a
// part turns about is a cell and a frame around it turns in place. The Z
// extent puts the box's centre layer where the sidecar's stem recipe ends.
constexpr IRMath::ivec3 kCompositeProofPartSize{9, 9, 13};

// The engine component composite_proof attaches to its frame, and what it
// types into the COMPONENTS panel's overrides input.
constexpr const char *kCompositeProofSpinComponent = "C_AutoSpin";
constexpr float kCompositeProofSpinRate = 0.02f;
constexpr const char *kCompositeProofSpinLiteral = "{ axis = { 0, 0, 1 }, radiansPerFrame = 0.02 }";

// What composite_proof authors from the loaded module, resolved in session_checks/
// from the sidecar's `compositeProof` entry at kCompositeProofPartSize.
struct CompositeProofSpec {
    ModuleSessionSpec stem_;
    ModuleSessionSpec frame_;
    std::vector<std::string> errors_;
};

namespace detail {

// An entity-scene part starts clear, so a click has nothing to pick until BAKE
// writes a blob. On a part of even extent the baked cells change at radius
// 1.6794 and 2.0981, so every radius the slider can hold around 1.9 bakes the
// same cells. An odd extent moves a change to 1.9495, and Builder::bakeSphere
// then refuses 1.9. In cells relative to (size / 2), the blob's front face is
// at z = -2 and a paint cell one further forward, at z = -3, is empty.
constexpr float kFirstWriteBlobRadius = 1.9f;

// Translation of a Ctrl+P voxel part of the scene's size: the middle of its
// box, (size - 1) / 2 cells in from the scene origin. Spelled from the scene
// origin rather than through derivePartPivot, so an assertion on where the
// editor seats a part does not read its expectation from the function that
// seats it.
inline IRMath::vec3 partPivot(IRMath::ivec3 sceneSize, IRMath::vec3 sceneOrigin) {
    return sceneOrigin +
           IRComponents::anchorLocalCenter(IRComponents::EntityAnchor::CORNER, sceneSize);
}

// The move-gizmo drag the part sessions share: press the X arrow just off the
// pivot and pull it along +x. The part follows by kGizmoDragPartDelta.
constexpr IRMath::vec3 kGizmoDragGrabOffset{0.75f, 0.0f, 0.0f};
constexpr IRMath::vec3 kGizmoDragPull{4.0f, 0.0f, 0.0f};
constexpr IRMath::vec3 kGizmoDragPartDelta{8.0f / 3.0f, 0.0f, 0.0f};

// Off-lattice handles have different visible coverage in the spatial and
// cardinal render paths, so each run aims at the centre of its drawn X arrow.
constexpr IRMath::vec3 kGizmoDragFarGrabOffsetSpatial{2.125f, 0.0625f, 0.0f};
constexpr IRMath::vec3 kGizmoDragFarGrabOffsetLegacy{1.625f, 0.0f, 0.0f};

// The gesture on the Z arrow, which a part turned about Z keeps, at
// kGizmoDragZoomZ. The arrow is one trixel column across there and a ring
// owns the columns beside it, so the grab is on the arrow's axis, in the
// middle of the stretch of shaft the rings leave clear.
constexpr float kGizmoDragZoomZ = 2.0f;
constexpr IRMath::vec3 kGizmoDragGrabOffsetZ{0.0f, 0.0f, 1.25f};
constexpr IRMath::vec3 kGizmoDragPullZ{0.0f, 0.0f, 4.0f};
constexpr IRMath::vec3 kGizmoDragPartDeltaZ{0.0f, 0.0f, 8.0f / 3.0f};

// One rotate-ring drag of `part_ring_turn`: press the ring about axis_ at
// grab_ and release at release_, both offsets from the part's pivot on the
// ring's circle at the session zoom, an eighth of a turn apart. Each grab is
// the middle of the longest arc its ring owns on screen at yaw 0, clear of the
// other two rings and the arrows. The arcs are read from a run, as
// dragPartGizmo's grab points are.
struct RingTurn {
    const char *segment_;
    const char *name_;
    const char *held_;
    IRMath::vec3 axis_;
    IRMath::vec3 grab_;
    IRMath::vec3 release_;
};
// A ring's radius in world units at kSessionZoom: 9 reference units, which a
// gizmo's constant pixel size divides by the zoom.
constexpr float kRingTurnRadius = 9.0f / kSessionZoom;
constexpr float kRingTurnDiagonal = kRingTurnRadius * 0.70710678f;
constexpr float kRingTurnMinDegrees = 10.0f;
constexpr RingTurn kRingTurns[] = {
    {"turn_x",
     "x_ring_turns_about_x",
     "x_turn_held",
     IRMath::vec3(1.0f, 0.0f, 0.0f),
     IRMath::vec3(0.0f, -kRingTurnDiagonal, -kRingTurnDiagonal),
     IRMath::vec3(0.0f, 0.0f, -kRingTurnRadius)},
    {"turn_y",
     "y_ring_turns_about_y",
     "y_turn_held",
     IRMath::vec3(0.0f, 1.0f, 0.0f),
     IRMath::vec3(-kRingTurnRadius, 0.0f, 0.0f),
     IRMath::vec3(-kRingTurnDiagonal, 0.0f, -kRingTurnDiagonal)},
    {"turn_z",
     "z_ring_turns_about_z",
     "z_turn_held",
     IRMath::vec3(0.0f, 0.0f, 1.0f),
     IRMath::vec3(-kRingTurnDiagonal, -kRingTurnDiagonal, 0.0f),
     IRMath::vec3(0.0f, -kRingTurnRadius, 0.0f)},
};

// The four gestures, on the seeded ground plane at the scene's centre — clear
// of the left-column GUI panels in screen space and clear of the ground's edges
// so every anchor face is exposed.
inline Recipe buildDragProbe(IRMath::ivec3 sceneSize, IRMath::vec3 sceneOrigin) {
    Builder builder("drag_probe", sceneSize, sceneOrigin);
    builder.withReferenceFurniture();

    // One step toward the camera from the seeded ground plane: the cells a
    // click on the ground's camera-facing face lands in.
    const int placeZ = sceneSize.z - 2;
    const int centerX = sceneSize.x / 2;
    const int centerY = sceneSize.y / 2;
    const IRMath::ivec3 placed(centerX, centerY, placeZ);
    const IRMath::ivec3 dragStart(centerX + 2, centerY, placeZ);
    const IRMath::ivec3 dragEnd(centerX + 5, centerY, placeZ);
    // Never touched by the recipe — catches an occupancy check that would pass
    // for a scene that is simply full (a seeded slab misread as authored work).
    const IRMath::ivec3 untouched(centerX - 3, centerY + 3, placeZ);

    // Fixed in the world, like the perimeter scale gizmo they are measured
    // against (main.cpp initEntities), so they hold at any scene size that
    // reaches them.
    const IRMath::ivec3 sceneWorldOrigin = IRMath::roundVec3HalfUp(sceneOrigin);
    const IRMath::ivec3 underGizmo(-6 - sceneWorldOrigin.x, -5 - sceneWorldOrigin.y, placeZ);
    const IRMath::ivec3 besideGizmo(-5 - sceneWorldOrigin.x, -4 - sceneWorldOrigin.y, placeZ);

    builder.segment("place");
    builder.click(placed);
    builder.expectOccupancy(placed, true, "click_places_voxel");
    builder.expectOccupancy(untouched, false, "untouched_stays_empty");

    // Press, move, release across four cells commits one box fill.
    builder.segment("drag");
    builder.dragBox(dragStart, dragEnd);
    for (int x = dragStart.x; x <= dragEnd.x; ++x) {
        const IRMath::ivec3 cell(x, dragStart.y, placeZ);
        builder.expectOccupancy(cell, true, "drag_fills_" + std::to_string(x));
    }
    builder.expectOccupancy(untouched, false, "drag_leaves_untouched_empty");

    // V flips the left-click gestures to erase; the carve click then removes the
    // voxel the first segment placed, leaving the dragged run intact. The arm
    // segment parks the cursor first so a carve that misses is diagnosable: the
    // pick assertion separates "aimed at the wrong voxel" from "the gesture
    // never reached the erase path".
    builder.segment("erase_arm");
    builder.toggleEraseMode();
    builder.hover(placed);
    builder.expectPick(placed, "erase_aim_hits_target");
    builder.expectOccupancy(placed, true, "hover_does_not_edit");

    builder.segment("erase");
    builder.click(placed);
    builder.expectOccupancy(placed, false, "erase_removes_voxel");
    builder.expectOccupancy(dragStart, true, "erase_spares_drag_run");

    // The scale gizmo's handles cross the near corner of the ground: one cell's
    // anchor face lies under a handle, and its diagonal neighbour's lies just
    // clear of it. In transform mode the handle owns the pixels it is drawn on
    // and no others, so a click beside it still edits. The neighbour goes
    // first: the covered cell, once placed, stands in front of its anchor face.
    // Place mode again first — the erase toggle is still on.
    builder.segment("gizmo_beside");
    builder.toggleEraseMode();
    builder.toggleTransformMode();
    builder.click(besideGizmo);
    builder.toggleTransformMode();
    builder.expectOccupancy(besideGizmo, true, "click_beside_gizmo_places_voxel");

    // Outside transform mode a click on the handle edits the cell beneath it.
    // The handle is drawn in front of the voxel that click places, and the
    // edit ray from that pixel enters the voxel.
    const std::optional<IRMath::vec3> handlePixel = builder.model().aimToPlace(underGizmo);
    if (!handlePixel)
        builder.recordError("drag_probe: no aim places the cell under the scale gizmo");
    builder.segment("gizmo_paint");
    builder.click(underGizmo);
    builder.expectOccupancy(underGizmo, true, "click_through_gizmo_places_voxel");

    // In transform mode the handle takes the click: an erase on that same
    // pixel, which picks the voxel it placed, is swallowed. A zero-length drag
    // is the editor's single-click gesture.
    builder.segment("gizmo_transform");
    builder.toggleTransformMode();
    builder.toggleEraseMode();
    if (handlePixel)
        builder.dragWorld(*handlePixel, *handlePixel);
    builder.toggleEraseMode();
    builder.toggleTransformMode();
    builder.expectPick(underGizmo, "handle_pixel_picks_the_covered_voxel");
    builder.expectOccupancy(underGizmo, true, "gizmo_keeps_its_own_pixels");

    // Ctrl+S through the recipe's own chord scheduling. The save-dispatch probe
    // drives the editor's save with a hand-written event list; this proves the
    // builder's `chordKey` timing drives it too — the modifier has to still be
    // held when the key press drains. The saved file itself is checked by the
    // 2d runner, which owns resolving the editor's run directory.
    builder.segment("save");
    builder.save();
    builder.expectOccupancy(dragStart, true, "save_leaves_scene_intact");

    return builder.finish();
}

// The I (far-side) place modifier, on the one fixture that can only be built
// with it: a cantilever, and the cell directly under its tip.
//
// The fixture is the whole argument. `below`'s three plain-place anchors are its
// +x, +y and +z neighbours (place lands at hit + normal, and the picker only
// ever reports a -x / -y / -z normal), and the recipe leaves all three empty —
// so `aimToPlace(below)` has no anchor at all and no plain gesture reaches the
// cell at any camera yaw. Only `clickBelow`, which inverts the arm tip's -z
// normal, reaches it — so this is a session that cannot be written without the
// modifier at all (docs/design/editor-authoring-friction.md §2g F-2g-1).
//
// Sequence: (1) stack a three-tier column off the seeded ground, (2) grow a
// two-cell arm out of its top in -x, (3) arm the assertion that `below` is
// still empty and the arm tip still stands, (4) I+click `below`.
inline Recipe buildPlaceBelow(IRMath::ivec3 sceneSize, IRMath::vec3 sceneOrigin) {
    Builder builder("place_below", sceneSize, sceneOrigin);

    const int gz = sceneSize.z - 1; // seeded ground plane (local z)
    const int cx = sceneSize.x / 2;
    const int cy = sceneSize.y / 2;

    // The arm reaches two cells out from the column in -x, the column stands
    // three tiers above the ground, and the untouched witness sits three cells
    // out in +y. A scene that clips any of those leaves the Alt click with a
    // different anchor (or none), which is a different test — so refuse it.
    if (cx < 3 || cy < 1 || gz < 3 || cy + 3 >= sceneSize.y) {
        builder.recordError(
            "place_below needs a scene at least 7 x " + std::to_string(cy + 4) + " x 5; got " +
            std::to_string(sceneSize.x) + " x " + std::to_string(sceneSize.y) + " x " +
            std::to_string(sceneSize.z)
        );
        return builder.finish();
    }

    // Each column cell is placed on the -z face of the one below it, marching
    // toward the camera — the only direction the plain gesture grows in z.
    const IRMath::ivec3 column[3] = {
        IRMath::ivec3(cx, cy, gz - 1),
        IRMath::ivec3(cx, cy, gz - 2),
        IRMath::ivec3(cx, cy, gz - 3),
    };
    // The arm grows sideways off the column's top tier, through -x faces.
    const IRMath::ivec3 armMid(cx - 1, cy, gz - 3);
    const IRMath::ivec3 armTip(cx - 2, cy, gz - 3);
    // Directly under the arm's tip. Its +x (armMid's own tier neighbour at
    // cx-1), +y and +z neighbours all stay empty, which is what makes it
    // unreachable without the modifier.
    const IRMath::ivec3 below(cx - 2, cy, gz - 2);
    // Never touched by the recipe, and one tier off the seeded slab so it is
    // empty to begin with — catches a check that would pass on a full scene.
    const IRMath::ivec3 untouched(cx - 2, cy + 3, gz - 1);

    builder.segment("column");
    for (const IRMath::ivec3 &cell : column)
        builder.click(cell);
    builder.expectOccupancy(column[2], true, "column_top_placed");

    builder.segment("cantilever");
    builder.click(armMid);
    builder.click(armTip);
    builder.expectOccupancy(armTip, true, "arm_tip_placed");

    // Its own segment: a segment's assertions all evaluate at segment end, so a
    // pre-click "still empty" check sharing the click's segment would read the
    // post-click state and pass no matter what the modifier did (see segment()).
    builder.segment("below_arm");
    builder.expectOccupancy(below, false, "below_starts_empty");
    builder.expectOccupancy(untouched, false, "untouched_starts_empty");

    // The gesture the issue is about. Without the inversion the same click
    // places at armTip + (0,0,-1) — one tier *above* the arm — so
    // voxel_placed_below reads empty and arm_tip_survives still passes: the
    // failure is specific to the modifier, not to the aim.
    builder.segment("below");
    builder.clickBelow(below);
    builder.expectOccupancy(below, true, "voxel_placed_below");
    builder.expectOccupancy(armTip, true, "arm_tip_survives");
    builder.expectOccupancy(untouched, false, "untouched_stays_empty");

    return builder.finish();
}

// The fill tool's drag preview, held across a capture.
//
// Each fill is three segments. The hover parks the cursor on the drag's end
// cell with no button down, so its frame is the held frame without the ghost.
// The held segment ends with the button down, and its assertion reads the
// texels the ghost owns. The release commits the fill.
//
// The place fills stand one tier above the seeded ground and none is one step
// toward the camera from another's anchor face, so each drag's ends stay
// aimable after the fills before it.
inline Recipe buildFillGhost(IRMath::ivec3 sceneSize, IRMath::vec3 sceneOrigin) {
    using IRMath::ivec3;
    Builder builder("fill_ghost", sceneSize, sceneOrigin);

    const int groundZ = sceneSize.z - 1;
    const int placeZ = groundZ - 1;
    const int cx = sceneSize.x / 2;
    const int cy = sceneSize.y / 2;
    if (cx < 5 || cy < 4 || cx + 6 >= sceneSize.x || cy + 5 >= sceneSize.y || groundZ < 1) {
        builder.recordError(
            "fill_ghost needs a scene at least 13 x 11 x 2; got " + std::to_string(sceneSize.x) +
            " x " + std::to_string(sceneSize.y) + " x " + std::to_string(sceneSize.z)
        );
        return builder.finish();
    }

    struct Fill {
        const char *label_;
        ivec3 start_;
        ivec3 end_;
    };
    const Fill fills[] = {
        {"one", ivec3(cx, cy, placeZ), ivec3(cx, cy, placeZ)},
        {"row", ivec3(cx + 2, cy, placeZ), ivec3(cx + 5, cy, placeZ)},
        {"slab", ivec3(cx + 1, cy + 3, placeZ), ivec3(cx + 3, cy + 5, placeZ)},
    };
    for (const Fill &fill : fills) {
        const std::string label = fill.label_;
        const ivec3 pastEnd = fill.end_ + ivec3(1, 0, 0);

        builder.segment((label + "_hover").c_str());
        builder.hover(fill.end_);
        builder.expectNoFillGhost(label + "_no_ghost_before_press");
        builder.expectOccupancy(fill.end_, false, label + "_hover_does_not_edit");

        builder.segment((label + "_held").c_str());
        builder.holdBox(fill.start_, fill.end_);
        builder.expectFillGhost(fill.start_, fill.end_, label + "_ghost_on_the_fill");
        builder.expectOccupancy(fill.start_, false, label + "_hold_does_not_commit");

        builder.segment((label + "_release").c_str());
        builder.releaseBox();
        builder.expectNoFillGhost(label + "_no_ghost_after_release");
        builder.expectOccupancy(fill.start_, true, label + "_release_fills_start");
        builder.expectOccupancy(fill.end_, true, label + "_release_fills_end");
        builder.expectOccupancy(pastEnd, false, label + "_release_stops_at_end");
    }

    // Ground cells with nothing one step toward the camera, so the whole
    // carved slab is in view.
    const ivec3 carveStart(cx - 5, cy - 4, groundZ);
    const ivec3 carveEnd(cx - 3, cy - 2, groundZ);
    const ivec3 carveMiddle(cx - 4, cy - 3, groundZ);
    const ivec3 pastCarve = carveEnd + ivec3(1, 0, 0);

    builder.segment("carve_hover");
    builder.toggleEraseMode();
    builder.hover(carveEnd);
    builder.expectNoFillGhost("carve_no_ghost_before_press");
    builder.expectOccupancy(carveEnd, true, "carve_hover_does_not_edit");

    builder.segment("carve_held");
    builder.holdBox(carveStart, carveEnd);
    builder.expectOccupancy(carveStart, true, "carve_hold_does_not_commit");

    builder.segment("carve_release");
    builder.releaseBox();
    builder.expectNoFillGhost("carve_no_ghost_after_release");
    builder.expectOccupancy(carveStart, false, "carve_release_clears_start");
    builder.expectOccupancy(carveMiddle, false, "carve_release_clears_middle");
    builder.expectOccupancy(carveEnd, false, "carve_release_clears_end");
    builder.expectOccupancy(pastCarve, true, "carve_release_stops_at_end");

    return builder.finish();
}

// One anchor, three faces, three neighbours — at two zooms.
//
// The anchor stands one tier above the seeded ground with nothing beside it, so
// all three of its camera-facing faces are exposed and each neighbour has
// exactly one way in: `clickFace` names the face, and the cell it asserts is
// the one that face's normal points at. A pick that confused two faces of the
// anchor would fill one neighbour twice and leave another empty.
//
// The two anchors sit far enough apart that neither one's neighbours cover a
// face of the other.
inline Recipe buildFacePick(IRMath::ivec3 sceneSize, IRMath::vec3 sceneOrigin) {
    using IRMath::ivec3;
    Builder builder("face_pick", sceneSize, sceneOrigin);
    builder.withReferenceFurniture();

    const int gz = sceneSize.z - 1; // seeded ground plane (local z)
    const int cx = sceneSize.x / 2;
    const int cy = sceneSize.y / 2;
    if (cx < 5 || cy < 2 || gz < 2 || cx + 3 >= sceneSize.x) {
        builder.recordError(
            "face_pick needs a scene at least 10 x 4 x 3; got " + std::to_string(sceneSize.x) +
            " x " + std::to_string(sceneSize.y) + " x " + std::to_string(sceneSize.z)
        );
        return builder.finish();
    }

    struct Pass {
        const char *label_;
        float zoom_;
        ivec3 anchor_;
    };
    const Pass passes[] = {
        {"zoom2", 2.0f, ivec3(cx - 3, cy, gz - 1)},
        {"zoom4", 4.0f, ivec3(cx + 3, cy, gz - 1)},
    };
    for (const Pass &pass : passes) {
        const std::string label(pass.label_);
        builder.segment((label + "_anchor").c_str(), pass.zoom_);
        builder.click(pass.anchor_);
        builder.expectOccupancy(pass.anchor_, true, label + "_anchor_placed");

        builder.segment((label + "_faces").c_str(), pass.zoom_);
        const char *const faceNames[3] = {"minus_x", "minus_y", "minus_z"};
        for (int face = 0; face < 3; ++face) {
            const ivec3 normal = kCameraFacingNormals[face];
            builder.clickFace(pass.anchor_, normal);
            builder.expectOccupancy(
                pass.anchor_ + normal,
                true,
                label + "_" + faceNames[face] + "_neighbour_placed"
            );
        }
        builder.expectPickMatchesRender(label + "_pick_matches_render");
    }

    return builder.finish();
}

// The rock — an irregular, no-symmetry, single-layer blob. The
// recipe assumes a scene at least ~11 wide in x/y and 5 deep in z (the peak
// voxel sits at gz - 4; the default 16³ satisfies both); the footprint and
// layers derive from the live dims so it stays centred and clear of the
// left-column GUI panels at any conforming size.
//
// Sequence: (1) clear the seeded ground slab down to a 5×5 central footprint,
// (2) build three asymmetric layers on that footprint, (3) carve two base
// corners for irregularity, (4) save. The clear runs first, while the ground is
// a single flat layer and every corner face is exposed — once rock voxels sit
// above the plane they occlude the (1,1,1) march to the cells behind them.
inline Recipe buildRock(IRMath::ivec3 sceneSize, IRMath::vec3 sceneOrigin) {
    Builder builder("rock", sceneSize, sceneOrigin);

    const int gz = sceneSize.z - 1; // seeded ground plane (local z)
    const int cx = sceneSize.x / 2;
    const int cy = sceneSize.y / 2;
    // 5×5 footprint kept as the rock's flat base; the rest of the ground plane
    // is erased so the saved asset is the rock, not a rock on a full slab.
    const IRMath::ivec3 fpLo(cx - 2, cy - 2, gz);
    const IRMath::ivec3 fpHi(cx + 2, cy + 2, gz);

    // --- Clear the ground slab down to the footprint --------------------
    // Four erase boxes framing the footprint. A box-drag erases the grid AABB
    // between its two clicked corners, so a single drag clears a whole strip;
    // the corners are all on the flat plane (no rock yet), so each is aimable.
    builder.segment("clear_ground");
    builder.toggleEraseMode();
    builder.dragBox(
        IRMath::ivec3(0, 0, gz),
        IRMath::ivec3(sceneSize.x - 1, fpLo.y - 1, gz)
    ); // low-y strip
    builder.dragBox(
        IRMath::ivec3(0, fpHi.y + 1, gz),
        IRMath::ivec3(sceneSize.x - 1, sceneSize.y - 1, gz)
    ); // high-y strip
    builder.dragBox(
        IRMath::ivec3(0, fpLo.y, gz),
        IRMath::ivec3(fpLo.x - 1, fpHi.y, gz)
    ); // low-x strip
    builder.dragBox(
        IRMath::ivec3(fpHi.x + 1, fpLo.y, gz),
        IRMath::ivec3(sceneSize.x - 1, fpHi.y, gz)
    );                         // high-x strip
    builder.toggleEraseMode(); // back to place mode for the build
    // Positive-fire: the footprint survived and the frame is gone. The corner /
    // edge checks also map how much of the plane the left GUI panels leave
    // clickable — a swallowed erase click fails its cleared-check loudly.
    builder.expectOccupancy(IRMath::ivec3(cx, cy, gz), true, "footprint_center_kept");
    builder.expectOccupancy(fpLo, true, "footprint_corner_kept");
    builder.expectOccupancy(IRMath::ivec3(0, 0, gz), false, "ground_tl_corner_cleared");
    builder
        .expectOccupancy(IRMath::ivec3(sceneSize.x - 1, 0, gz), false, "ground_tr_corner_cleared");
    builder
        .expectOccupancy(IRMath::ivec3(0, sceneSize.y - 1, gz), false, "ground_bl_corner_cleared");
    builder.expectOccupancy(
        IRMath::ivec3(sceneSize.x - 1, sceneSize.y - 1, gz),
        false,
        "ground_br_corner_cleared"
    );
    builder.expectOccupancy(IRMath::ivec3(cx, 0, gz), false, "ground_low_y_edge_cleared");
    builder.expectOccupancy(IRMath::ivec3(0, cy, gz), false, "ground_low_x_edge_cleared");

    // --- Build the blob on the footprint --------------------------------
    // Base: the full 5×5 on the layer one step toward the camera from the
    // footprint, each cell anchored to the footprint face below it.
    builder.segment("build_base");
    builder.dragBox(IRMath::ivec3(fpLo.x, fpLo.y, gz - 1), IRMath::ivec3(fpHi.x, fpHi.y, gz - 1));
    builder.expectOccupancy(IRMath::ivec3(cx, cy, gz - 1), true, "base_layer_filled");
    builder.expectOccupancy(fpLo, true, "footprint_survives_base");

    // Middle: an offset 3×4 slab — deliberately off-centre so the blob has no
    // mirror symmetry (the rock's defining property vs the mushroom/ant).
    builder.segment("build_mid");
    builder.dragBox(IRMath::ivec3(cx - 1, cy - 2, gz - 2), IRMath::ivec3(cx + 1, cy + 1, gz - 2));
    builder.expectOccupancy(IRMath::ivec3(cx, cy, gz - 2), true, "mid_layer_filled");

    // Cap: a 2×2 bump plus a single peak one cell off the axis.
    builder.segment("build_cap");
    builder.dragBox(IRMath::ivec3(cx - 1, cy - 1, gz - 3), IRMath::ivec3(cx, cy, gz - 3));
    builder.click(IRMath::ivec3(cx, cy - 1, gz - 4));
    builder.expectOccupancy(IRMath::ivec3(cx, cy - 1, gz - 4), true, "peak_placed");

    // --- Carve two base corners for irregularity ------------------------
    // Arm each carve in its own segment: hover the corner and pick-assert
    // the aim while the voxel is still there (an erase is not
    // diagnosable from occupancy alone, and a pick check must fire before the
    // click removes its own target, or the ray falls through to the cell behind).
    const IRMath::ivec3 carveA(fpLo.x, fpHi.y, gz - 1);
    const IRMath::ivec3 carveB(fpHi.x, fpLo.y, gz - 1);
    builder.segment("carve_arm_a");
    builder.toggleEraseMode();
    builder.hover(carveA);
    builder.expectPick(carveA, "carve_aim_hits_corner_a");
    builder.expectOccupancy(carveA, true, "carve_target_present_a");

    builder.segment("carve_a");
    builder.click(carveA);
    builder.expectOccupancy(carveA, false, "carve_removed_corner_a");

    // carveB is armed in its own segment too — a hover/pick-assert issued
    // within the same shot as its click is evaluated after all of that
    // shot's inputs fire (segments are shot boundaries, not per-event
    // checkpoints), so it would see the post-click state instead of pre-arm.
    builder.segment("carve_arm_b");
    builder.hover(carveB);
    builder.expectPick(carveB, "carve_aim_hits_corner_b");
    builder.expectOccupancy(carveB, true, "carve_target_present_b");

    builder.segment("carve_b");
    builder.click(carveB);
    builder.expectOccupancy(carveB, false, "carve_removed_corner_b");
    builder.expectOccupancy(IRMath::ivec3(cx, cy, gz - 1), true, "carve_spares_center");
    builder.toggleEraseMode();

    // --- Save -----------------------------------------------------------
    builder.segment("save");
    builder.save();
    builder.expectOccupancy(IRMath::ivec3(cx, cy, gz - 1), true, "scene_intact_after_save");

    return builder.finish();
}

// The mushroom — a radially-symmetric cap + stem authored with X+Y mirror
// symmetry. The mirror planes sit at the scene centre (offset
// (size-1)/2 per axis, matching the editor's applyEdit reflection), so a voxel
// authored at the low/front quadrant cell (cx-1, cy-1) fills all four of
// {cx-1,cx}×{cy-1,cy}. Assumes a scene at least ~12 wide in x/y and ~6 deep in z
// (the default 16³ satisfies both); geometry derives from the live dims so it
// stays centred and clear of the left-column GUI panels.
//
// Sequence: (1) clear the seeded ground slab down to the 2×2 stem base with
// symmetry OFF (framing erase drags on the flat plane, every corner exposed),
// (2) enable X+Y mirror and grow a 2×2 stem column, asserting the mirror-created
// cells and hover-probing one (the mirror positive fire), (3) add a cap layer (K)
// and grow a wider disc, (4) hide/show the cap layer, (5) save + reload.
inline Recipe buildMushroom(IRMath::ivec3 sceneSize, IRMath::vec3 sceneOrigin) {
    Builder builder("mushroom", sceneSize, sceneOrigin);

    const int gz = sceneSize.z - 1; // seeded ground plane (local z)
    const int cx = sceneSize.x / 2; // mirror plane between cx-1 and cx
    const int cy = sceneSize.y / 2;
    const int lx = cx - 1; // low/front quadrant cell adjacent to the X plane
    const int ly = cy - 1; // ... and the Y plane

    // --- Clear the ground slab down to the 2×2 stem base (symmetry OFF) ------
    // Four erase strips framing {cx-1,cx}×{cy-1,cy}; all corners are on the flat
    // plane (no stem yet) so each is aimable, same as the rock's ground clear.
    builder.segment("clear_ground");
    builder.toggleEraseMode();
    builder.dragBox(
        IRMath::ivec3(0, 0, gz),
        IRMath::ivec3(sceneSize.x - 1, ly - 1, gz)
    ); // low-y strip
    builder.dragBox(
        IRMath::ivec3(0, cy + 1, gz),
        IRMath::ivec3(sceneSize.x - 1, sceneSize.y - 1, gz)
    );                                                                        // high-y strip
    builder.dragBox(IRMath::ivec3(0, ly, gz), IRMath::ivec3(lx - 1, cy, gz)); // low-x strip
    builder.dragBox(
        IRMath::ivec3(cx + 1, ly, gz),
        IRMath::ivec3(sceneSize.x - 1, cy, gz)
    );                         // high-x strip
    builder.toggleEraseMode(); // back to place mode
    builder.expectOccupancy(IRMath::ivec3(lx, ly, gz), true, "stem_base_kept");
    builder.expectOccupancy(IRMath::ivec3(cx, cy, gz), true, "stem_base_far_corner_kept");
    builder.expectOccupancy(IRMath::ivec3(0, 0, gz), false, "ground_corner_cleared");
    builder.expectOccupancy(
        IRMath::ivec3(sceneSize.x - 1, sceneSize.y - 1, gz),
        false,
        "ground_far_cleared"
    );

    // --- Stem: a 2×2 central column, authored one quadrant with X+Y mirror ---
    builder.segment("stem");
    builder.enableSymmetry(true, true, false);
    builder.click(IRMath::ivec3(lx, ly, gz - 1));
    builder.click(IRMath::ivec3(lx, ly, gz - 2));
    builder.click(IRMath::ivec3(lx, ly, gz - 3));
    // Positive fire for mirroring: every one of these is a *mirror-created*
    // cell — the recipe only ever clicked (lx, ly, ·), so a broken mirror
    // leaves them empty and fails the run. The
    // checks read the live editable set, not the shadow model, so they can't be
    // fooled by the builder's own bookkeeping.
    builder.expectOccupancy(IRMath::ivec3(cx, ly, gz - 1), true, "stem_x_mirror_filled");
    builder.expectOccupancy(IRMath::ivec3(lx, cy, gz - 1), true, "stem_y_mirror_filled");
    builder.expectOccupancy(IRMath::ivec3(cx, cy, gz - 1), true, "stem_xy_mirror_filled");
    builder.expectOccupancy(IRMath::ivec3(cx, cy, gz - 3), true, "stem_xy_mirror_top_filled");

    // --- Cap: a wide flat disc on a new layer -------------------------------
    // Grown with -x-face and -z-face clicks only. A single voxel's -y face does
    // not reliably place its -y neighbour at the cardinal (yaw-0) camera — the
    // iso-projected -y-face aim mis-picks and the click no-ops — so the recipe
    // never depends on it and takes the cap's y-thickness from the Y mirror
    // instead (see docs/design/editor-authoring-friction.md). The disc is
    // therefore wide in x with a 2-cell y depth: a flat cap, symmetric about
    // both mirror planes.
    const int cz = gz - 4; // main cap disc, one step above the stem top
    builder.addLayer();
    builder.segment("cap");
    builder.click(IRMath::ivec3(lx, ly, cz));     // over the stem top (-z anchor)
    builder.click(IRMath::ivec3(lx - 1, ly, cz)); // -x
    builder.click(IRMath::ivec3(lx - 2, ly, cz)); // wider -x
    // A second, narrower tier one step up (-z on the disc) for a domed profile.
    builder.click(IRMath::ivec3(lx, ly, cz - 1));
    builder.click(IRMath::ivec3(lx - 1, ly, cz - 1));
    // Every check is a mirror-created cell — the recipe only ever clicked
    // (·, ly, ·) on the low-x side, so a broken mirror leaves these empty. The X
    // mirror supplies the far-x arm, the Y mirror the cap's y depth.
    builder.expectOccupancy(IRMath::ivec3(cx, cy, cz), true, "cap_xy_mirror_centre"); // (8,8,cz)
    builder.expectOccupancy(
        IRMath::ivec3(cx + 2, ly, cz),
        true,
        "cap_x_mirror_arm"
    ); // (10,7,cz) mirror of (5,7)
    builder.expectOccupancy(
        IRMath::ivec3(lx - 1, cy, cz),
        true,
        "cap_y_mirror_arm"
    ); // (6,8,cz) Y mirror of (6,7)
    builder.expectOccupancy(
        IRMath::ivec3(cx + 1, cy, cz),
        true,
        "cap_xy_mirror_arm"
    ); // (9,8,cz) XY mirror of (6,7)
    builder.expectOccupancy(
        IRMath::ivec3(cx, cy, cz - 1),
        true,
        "cap_dome_mirror"
    ); // (8,8,cz-1) XY mirror of the dome tier

    // --- Visibility: hide then show the cap layer (positive fire) -----------
    builder.segment("cap_hide");
    builder.toggleActiveLayerVisibility();
    builder.expectOccupancy(IRMath::ivec3(lx, ly, cz), false, "cap_hidden_reads_empty");
    builder.expectOccupancy(IRMath::ivec3(lx, ly, gz - 1), true, "stem_visible_when_cap_hidden");
    builder.segment("cap_show");
    builder.toggleActiveLayerVisibility();
    builder.expectOccupancy(IRMath::ivec3(lx, ly, cz), true, "cap_shown_again");

    // --- Save + reload round-trip -------------------------------------------
    builder.segment("save");
    builder.save();
    builder.expectOccupancy(IRMath::ivec3(cx, cy, gz - 1), true, "scene_intact_after_save");
    builder.segment("reload");
    builder.reload();
    builder.expectOccupancy(IRMath::ivec3(lx, ly, gz - 1), true, "stem_survives_reload");
    builder.expectOccupancy(IRMath::ivec3(cx, cy, gz - 1), true, "stem_mirror_survives_reload");
    builder.expectOccupancy(IRMath::ivec3(lx, ly, cz), true, "cap_survives_reload");

    return builder.finish();
}

// Body rows the ant occupies along y, back to front: abdomen 5, petiole 1,
// thorax 5, neck 1, head 2, antennae 2. The block is centred in the scene's y
// span so the ant stays clear of both ends of the plane.
inline constexpr int kAntBodyRows = 16;

// How far a leg tip lands from the body column it grows out of, and how many
// tiers the body stands above the ground plane. Both bound the scene the ant
// fits in, so the precondition below derives its minimums from them rather
// than restating them as literals that could drift apart.
inline constexpr int kAntLegReach = 5;
inline constexpr int kAntBodyTiers = 2;

// The ant — the largest session. A bilaterally
// symmetric body authored entirely from its low-x half under an **X mirror**,
// with six legs as three mirrored pairs and four named layers (abdomen, thorax,
// legs, head) stacked on the default layer the kept ground footprint lands on.
// Runs at the plan's `--scene-size 20 20 20`; anything that would clip the ant
// is a recipe error rather than a silently smaller animal.
//
// Sequence: (1) enable the X mirror **before** the ground clear, so the eight
// erase drags that carve the ant's silhouette out of the seeded slab are
// themselves authored on one half only, (2) abdomen layer — two domed tiers,
// (3) thorax layer, (4) legs layer — three chains of `-x`-face clicks marching
// out of the thorax side, each mirrored into its opposite leg, (5) head layer
// plus eyes, (6) `[` back to the legs layer and hide/show it, (7) save + reload.
//
// Every occupancy check names a **mirror-created** cell or a cell the mirror was
// responsible for clearing, so the whole session is a positive fire for
// mirroring — the recipe never clicks past the mirror plane.
//
// The body grows only in `-x` and `-z` from the seeded plane: a voxel's `-y`
// face does not reliably place its `-y` neighbour at the cardinal camera,
// so no gesture here depends on one. Rows along y are reached from the
// ground plane below them instead, which is why each tier is a box drag whose
// two corners sit over kept footprint rather than a march along the body.
inline Recipe buildAnt(IRMath::ivec3 sceneSize, IRMath::vec3 sceneOrigin) {
    using IRMath::ivec3;
    Builder builder("ant", sceneSize, sceneOrigin);

    const int gz = sceneSize.z - 1;     // seeded ground plane (local z)
    const int lx = sceneSize.x / 2 - 1; // low-x cell adjacent to the mirror plane
    const int y0 = (sceneSize.y - kAntBodyRows) / 2;
    // The X mirror pairs cell x with sceneSize.x-1-x (plane at (size-1)/2, the
    // one mirrorCenterOffset seats). Naming it keeps every "the mirror made
    // this" assertion below readable as exactly that.
    const auto mirrorX = [&](int x) { return sceneSize.x - 1 - x; };

    // Clipping the legs, the body's length, or its tiers authors a different
    // animal and saves it anyway, so refuse the scene instead. lx and y0 are
    // derived from sceneSize, so each bound is stated once and the message
    // reports what the guard actually enforces.
    const int minHalfWidth = kAntLegReach + 1;
    if (lx < minHalfWidth || y0 < 1 || gz < kAntBodyTiers) {
        builder.recordError(
            "ant needs a scene at least " + std::to_string((minHalfWidth + 1) * 2) + " x " +
            std::to_string(kAntBodyRows + 2) + " x " + std::to_string(kAntBodyTiers + 1) +
            "; got " + std::to_string(sceneSize.x) + " x " + std::to_string(sceneSize.y) + " x " +
            std::to_string(sceneSize.z)
        );
        return builder.finish();
    }

    // Where each leg's outermost click lands; the assertions below read it back
    // on both sides of the mirror.
    const int legTipX = lx - kAntLegReach;

    const int abdomenLoY = y0;
    const int abdomenHiY = y0 + 4;
    const int petioleY = y0 + 5;
    const int thoraxLoY = y0 + 6;
    const int thoraxHiY = y0 + 10;
    const int neckY = y0 + 11;
    const int headLoY = y0 + 12;
    const int headHiY = y0 + 13;
    const int antennaLoY = y0 + 14;
    const int antennaHiY = y0 + 15;

    // --- Carve the silhouette out of the seeded ground slab -----------------
    // With the mirror on, each drag clears its own low-x strip and the
    // reflection clears the matching high-x one, so the whole plane is framed
    // from half the gestures. Runs first, while the plane is flat and every
    // corner face is exposed (once a tier sits above it, the (1,1,1) march to
    // the cells behind is occluded). What survives IS the ant's underside: the
    // body outline, plus the two antenna stalks.
    builder.segment("clear_ground");
    builder.enableSymmetry(true, false, false);
    builder.toggleEraseMode();
    builder.dragBox(ivec3(0, 0, gz), ivec3(lx, abdomenLoY - 1, gz));
    builder.dragBox(ivec3(0, antennaHiY + 1, gz), ivec3(lx, sceneSize.y - 1, gz));
    builder.dragBox(ivec3(0, abdomenLoY, gz), ivec3(lx - 3, abdomenHiY, gz));
    builder.dragBox(ivec3(0, petioleY, gz), ivec3(lx - 1, petioleY, gz));
    builder.dragBox(ivec3(0, thoraxLoY, gz), ivec3(lx - 2, thoraxHiY, gz));
    builder.dragBox(ivec3(0, neckY, gz), ivec3(lx - 1, neckY, gz));
    builder.dragBox(ivec3(0, headLoY, gz), ivec3(lx - 2, antennaHiY, gz));
    // The antennae are the head's two outer columns run forward; erase the
    // inner pair the head strip would otherwise have kept.
    builder.dragBox(ivec3(lx, antennaLoY, gz), ivec3(lx, antennaHiY, gz));
    builder.toggleEraseMode();

    // The kept width of each body segment is set by where its erase strip
    // stopped on ONE side — the other side is the mirror's work, so a broken
    // mirror leaves the high-x half of the plane fully slabbed and fails here.
    builder.expectOccupancy(ivec3(lx, abdomenLoY + 2, gz), true, "abdomen_footprint_kept");
    builder
        .expectOccupancy(ivec3(mirrorX(lx - 2), abdomenLoY + 2, gz), true, "abdomen_mirror_kept");
    builder.expectOccupancy(ivec3(lx - 3, abdomenLoY + 2, gz), false, "abdomen_side_cleared");
    builder.expectOccupancy(
        ivec3(mirrorX(lx - 3), abdomenLoY + 2, gz),
        false,
        "abdomen_side_mirror_cleared"
    );
    builder.expectOccupancy(ivec3(lx, petioleY, gz), true, "petiole_kept");
    builder.expectOccupancy(ivec3(lx - 1, petioleY, gz), false, "waist_pinched");
    builder.expectOccupancy(ivec3(mirrorX(lx - 1), petioleY, gz), false, "waist_mirror_pinched");
    builder.expectOccupancy(ivec3(lx - 1, antennaLoY, gz), true, "antenna_kept");
    builder.expectOccupancy(ivec3(mirrorX(lx - 1), antennaHiY, gz), true, "antenna_mirror_kept");
    builder.expectOccupancy(ivec3(lx, antennaLoY, gz), false, "antenna_gap_cleared");
    // The plane is fully reachable at 16³, but a larger scene can push its
    // edges under the left GUI panels. The ant is a 20³ session, so all four
    // corners are instrumented: a swallowed erase drag fails here instead of
    // shipping a slab in the asset.
    builder.expectOccupancy(ivec3(0, 0, gz), false, "ground_corner_lo_cleared");
    builder.expectOccupancy(ivec3(sceneSize.x - 1, 0, gz), false, "ground_corner_hi_x_cleared");
    builder.expectOccupancy(ivec3(0, sceneSize.y - 1, gz), false, "ground_corner_hi_y_cleared");
    builder.expectOccupancy(
        ivec3(sceneSize.x - 1, sceneSize.y - 1, gz),
        false,
        "ground_corner_hi_cleared"
    );

    // --- Abdomen: two domed tiers on their own layer ------------------------
    builder.addLayer();
    builder.segment("abdomen");
    builder.dragBox(ivec3(lx - 1, abdomenLoY + 1, gz - 1), ivec3(lx, abdomenHiY - 1, gz - 1));
    builder.dragBox(ivec3(lx - 1, abdomenLoY + 1, gz - 2), ivec3(lx, abdomenHiY - 2, gz - 2));
    builder
        .expectOccupancy(ivec3(mirrorX(lx), abdomenLoY + 1, gz - 1), true, "abdomen_tier2_mirror");
    builder.expectOccupancy(
        ivec3(mirrorX(lx - 1), abdomenHiY - 1, gz - 1),
        true,
        "abdomen_tier2_mirror_edge"
    );
    builder
        .expectOccupancy(ivec3(mirrorX(lx), abdomenLoY + 1, gz - 2), true, "abdomen_tier3_mirror");

    // --- Thorax: the leg-bearing tier, on its own layer ---------------------
    builder.addLayer();
    builder.segment("thorax");
    builder.dragBox(ivec3(lx - 1, thoraxLoY, gz - 1), ivec3(lx, thoraxHiY, gz - 1));
    builder
        .expectOccupancy(ivec3(mirrorX(lx - 1), thoraxLoY, gz - 1), true, "thorax_mirror_filled");
    builder.expectOccupancy(ivec3(mirrorX(lx), thoraxHiY, gz - 1), true, "thorax_mirror_far_row");
    // The waist is what makes this an ant and not a loaf: the petiole and neck
    // rows stay one tier tall, so a tier drag that overran its y range shows up
    // as a filled cell here rather than as a subtly wrong silhouette.
    builder.expectOccupancy(ivec3(lx, petioleY, gz - 1), false, "waist_stays_one_tier");

    // --- Legs: three chains of -x-face clicks, each mirrored into its pair ---
    // The only gesture in the session that grows sideways out of standing
    // geometry rather than up off the plane, so it is armed with a pick
    // assertion first — and in its own segment, since the aim names a
    // cell the very next click builds off.
    builder.addLayer();
    builder.segment("legs_arm");
    builder.hover(ivec3(lx - 2, thoraxLoY, gz - 1));
    builder.expectPick(ivec3(lx - 1, thoraxLoY, gz - 1), "leg_aim_hits_thorax_face");

    builder.segment("legs");
    const int legRows[3] = {thoraxLoY, thoraxLoY + 2, thoraxLoY + 4};
    for (int legIndex = 0; legIndex < 3; ++legIndex) {
        const int legY = legRows[legIndex];
        // Each click anchors on the one before it, so the chain is what walks
        // the leg outward; the mirror builds its pair at the same time.
        for (int x = lx - 2; x >= legTipX; --x)
            builder.click(ivec3(x, legY, gz - 1));
        const std::string tag = std::to_string(legIndex + 1);
        builder.expectOccupancy(ivec3(legTipX, legY, gz - 1), true, "leg_" + tag + "_tip");
        builder.expectOccupancy(
            ivec3(mirrorX(legTipX), legY, gz - 1),
            true,
            "leg_" + tag + "_mirror_tip"
        );
    }
    // The gaps are what make these six legs rather than two slabs: a chain that
    // smeared along y, or a box fill standing in for the clicks, fills them.
    builder.expectOccupancy(ivec3(legTipX, thoraxLoY + 1, gz - 1), false, "leg_gap_1_empty");
    builder.expectOccupancy(
        ivec3(mirrorX(legTipX), thoraxLoY + 3, gz - 1),
        false,
        "leg_gap_2_mirror_empty"
    );

    // --- Head + eyes on the last layer --------------------------------------
    builder.addLayer();
    builder.segment("head");
    builder.dragBox(ivec3(lx - 1, headLoY, gz - 1), ivec3(lx, headHiY, gz - 1));
    builder.click(ivec3(lx - 1, headHiY, gz - 2));
    builder.expectOccupancy(ivec3(mirrorX(lx - 1), headLoY, gz - 1), true, "head_mirror_filled");
    builder.expectOccupancy(ivec3(mirrorX(lx - 1), headHiY, gz - 2), true, "eye_mirror_placed");
    builder.expectOccupancy(ivec3(lx, neckY, gz - 1), false, "neck_stays_one_tier");

    // --- Layer select + visibility ------------------------------------------
    // Five layers exist now (default, abdomen, thorax, legs, head) and the head
    // is active, so one `[` lands on the legs. Hiding it zeroes only the legs'
    // alpha — the thorax and head cells beside them stay lit, which is what
    // separates "the hide worked" from "`[` selected the wrong layer".
    builder.segment("legs_hide");
    builder.selectPrevLayer();
    builder.toggleActiveLayerVisibility();
    builder.expectOccupancy(ivec3(legTipX, thoraxLoY, gz - 1), false, "legs_hidden_read_empty");
    builder.expectOccupancy(ivec3(mirrorX(legTipX), thoraxLoY, gz - 1), false, "leg_mirror_hidden");
    builder.expectOccupancy(ivec3(lx - 1, thoraxLoY, gz - 1), true, "thorax_lit_while_legs_hidden");
    builder.expectOccupancy(
        ivec3(mirrorX(lx - 1), headLoY, gz - 1),
        true,
        "head_lit_while_legs_hidden"
    );

    // Restore before saving — a hidden layer's voxels write out as empty.
    builder.segment("legs_show");
    builder.toggleActiveLayerVisibility();
    builder.selectNextLayer();
    builder.expectOccupancy(ivec3(legTipX, thoraxLoY, gz - 1), true, "legs_shown_again");

    // --- Save + reload round-trip -------------------------------------------
    builder.segment("save");
    builder.save();
    builder.expectOccupancy(ivec3(lx, thoraxLoY, gz - 1), true, "scene_intact_after_save");

    // Five layers through the round-trip (the mushroom took two), so the
    // reload checks read one cell per authored layer plus the waist, which
    // must still be empty — a load that filled it would read as "intact".
    builder.segment("reload");
    builder.reload();
    builder.expectOccupancy(
        ivec3(mirrorX(lx), abdomenLoY + 1, gz - 2),
        true,
        "abdomen_survives_reload"
    );
    builder
        .expectOccupancy(ivec3(mirrorX(lx - 1), thoraxLoY, gz - 1), true, "thorax_survives_reload");
    builder.expectOccupancy(
        ivec3(mirrorX(legTipX), thoraxLoY + 4, gz - 1),
        true,
        "leg_survives_reload"
    );
    builder
        .expectOccupancy(ivec3(mirrorX(lx - 1), antennaHiY, gz), true, "antenna_survives_reload");
    builder.expectOccupancy(ivec3(lx, petioleY, gz - 1), false, "waist_survives_reload");

    return builder.finish();
}

// Wing colour and body colour, as palette-grid indices (palette.hpp). The bird
// is the first recipe to paint with more than one swatch, so the two are named
// rather than spelled as bare indices at their four use sites.
inline constexpr int kBirdBodySwatch = 6;  // blue
inline constexpr int kBirdWingSwatch = 15; // near-white

// Playback rate the bird's FPS slider is dragged to before saving —
// deliberately off the editor's default (12.0, animation.hpp) so the
// committed asset carries a rate the session actually chose.
inline constexpr float kBirdFps = 20.0f;

// The bird — the first two-frame entity. A small X-mirrored body with a wing
// pair authored twice: frame 0 holds the wings level, frame 1 raises them into
// a stepped upstroke, so stepping the two frames is a flap. Runs at the default
// 16 cubed.
//
// It is also the first recipe to click the palette (selectPaletteSwatch) and the
// first to touch the animation frames, so it carries the positive fires for
// both: a body cell and a wing cell are asserted to hold *different* palette
// colours, and each frame is asserted to hold the other frame's wing pose as
// EMPTY. A duplicate that never diverged, or a frame step that silently stayed
// put, reads as one pose in both frames and fails.
//
// Sequence: (1) X mirror on and clear the seeded slab down to the belly
// footprint, (2) pick the body swatch and build body + head, (3) pick the wing
// swatch and run the wings out level, (4) `D` to duplicate the frame, (5) on the
// copy, erase the outer wing and step it up and out, (6) `Left` back to frame 0
// and `Right` forward again, asserting each pose in place, (7) save.
//
// Every wing cell grows in `-x` or `-z` from the cell before it, so the wing's
// y depth is two rows authored independently rather than one row widened.
// The upstroke is built tier by
// tier rather than chain by chain for the same reason the ant interleaves its
// legs: finishing the y==7 chain first would put its outermost voxel in front
// of the y==8 chain's next anchor, and the aim would be occluded.
//
// The pose that reads as "wings down" is authored as frame 0's LEVEL wing, not
// as a droop: the picker exposes only the -x / -y / -z faces, so no gesture can
// place a voxel BELOW standing geometry (see the friction log). Frame 1 adds
// the raised pose on top, which is the direction the tool set actually affords.
inline Recipe buildBird(IRMath::ivec3 sceneSize, IRMath::vec3 sceneOrigin) {
    using IRMath::ivec3;
    Builder builder("bird", sceneSize, sceneOrigin);

    const int gz = sceneSize.z - 1;     // seeded ground plane (local z)
    const int lx = sceneSize.x / 2 - 1; // low-x cell adjacent to the mirror plane
    const int cy = sceneSize.y / 2;
    const auto mirrorX = [&](int x) { return sceneSize.x - 1 - x; };

    // Body rows along y, and how far the wing reaches out in -x. Both bound the
    // scene the bird fits in, so the guard below derives from them.
    const int bodyLoY = cy - 2;
    const int bodyHiY = cy + 1;
    const int wingReach = 3;
    const int wingRows[2] = {cy - 1, cy};

    // A scene too small clips the wing or the body and saves the result anyway,
    // so refuse it outright rather than authoring a smaller animal.
    // The upstroke's tip sits four tiers above the ground plane, so the scene
    // needs five z slices; anything less clips the wing and saves it clipped.
    const int wingLift = 4;
    if (lx < wingReach + 1 || bodyLoY < 1 || bodyHiY > sceneSize.y - 2 || gz < wingLift) {
        builder.recordError(
            "bird needs a scene at least " + std::to_string((wingReach + 2) * 2) + " x " +
            std::to_string(bodyHiY - bodyLoY + 3) + " x " + std::to_string(wingLift + 1) +
            "; got " + std::to_string(sceneSize.x) + " x " + std::to_string(sceneSize.y) + " x " +
            std::to_string(sceneSize.z)
        );
        return builder.finish();
    }

    // --- Clear the seeded slab down to the belly footprint ------------------
    // With the X mirror on, each low-x erase drag clears its own strip and the
    // reflection clears the matching high-x one, so the whole plane is
    // framed from three gestures. Runs first, while the plane is flat and every
    // corner face is exposed.
    builder.segment("clear_ground");
    builder.enableSymmetry(true, false, false);
    builder.toggleEraseMode();
    builder.dragBox(ivec3(0, 0, gz), ivec3(lx, bodyLoY - 1, gz));
    builder.dragBox(ivec3(0, bodyHiY + 1, gz), ivec3(lx, sceneSize.y - 1, gz));
    builder.dragBox(ivec3(0, bodyLoY, gz), ivec3(lx - 1, bodyHiY, gz));
    builder.toggleEraseMode();
    builder.expectOccupancy(ivec3(lx, bodyLoY, gz), true, "belly_footprint_kept");
    builder.expectOccupancy(ivec3(mirrorX(lx), bodyHiY, gz), true, "belly_mirror_kept");
    builder.expectOccupancy(ivec3(lx - 1, cy, gz), false, "belly_side_cleared");
    builder.expectOccupancy(ivec3(0, 0, gz), false, "ground_corner_lo_cleared");
    builder.expectOccupancy(
        ivec3(sceneSize.x - 1, sceneSize.y - 1, gz),
        false,
        "ground_corner_hi_cleared"
    );

    // --- Body + head, in the body swatch ------------------------------------
    // The swatch click is a GUI-canvas gesture, not a scene one, so it is the
    // one op in the recipe whose aim resolves through guiTrixelToScreenPx.
    builder.segment("body");
    builder.selectPaletteSwatch(kBirdBodySwatch);
    builder.dragBox(ivec3(lx, bodyLoY, gz - 1), ivec3(lx, bodyHiY, gz - 1));
    builder.click(ivec3(lx, bodyHiY, gz - 2)); // head, over the front of the body
    builder.expectVoxelColor(ivec3(lx, wingRows[0], gz - 1), kBirdBodySwatch, "body_takes_swatch");
    builder.expectOccupancy(ivec3(mirrorX(lx), bodyHiY, gz - 2), true, "head_mirror_placed");
    builder.expectOccupancy(ivec3(lx, bodyLoY, gz - 2), false, "body_stays_one_tier");

    // --- Wings, level (frame 0), in the wing swatch -------------------------
    // Each click anchors on the one before it, so the chain is what walks the
    // wing outward; the mirror builds the opposite wing at the same time.
    builder.segment("wings_level");
    builder.selectPaletteSwatch(kBirdWingSwatch);
    for (int row : wingRows)
        for (int step = 1; step <= wingReach; ++step)
            builder.click(ivec3(lx - step, row, gz - 1));
    const ivec3 levelTip(lx - wingReach, wingRows[0], gz - 1);
    builder.expectVoxelColor(levelTip, kBirdWingSwatch, "wing_takes_second_swatch");
    // The discriminator for the second swatch click: picking a new colour must
    // change what the NEXT edit paints, not repaint what is already placed.
    builder.expectVoxelColor(
        ivec3(lx, wingRows[0], gz - 1),
        kBirdBodySwatch,
        "body_keeps_first_swatch"
    );
    builder
        .expectOccupancy(ivec3(mirrorX(levelTip.x), levelTip.y, gz - 1), true, "wing_mirror_tip");

    // --- Duplicate the frame ------------------------------------------------
    // D is also the camera-right binding, so the duplicate closes its
    // segment and the next one re-applies the camera before anything is aimed.
    builder.segment("duplicate");
    builder.duplicateFrame();

    // --- Wings, raised (frame 1) --------------------------------------------
    // Erase the outer level wing, then step what is left up and out. Frame 0
    // keeps its level wing: the edit lands in the duplicate only.
    builder.segment("wings_raise_clear");
    builder.toggleEraseMode();
    builder.dragBox(
        ivec3(lx - wingReach, wingRows[0], gz - 1),
        ivec3(lx - wingReach + 1, wingRows[1], gz - 1)
    );
    builder.toggleEraseMode();
    builder.expectOccupancy(levelTip, false, "level_tip_erased_on_copy");
    builder.expectOccupancy(ivec3(lx - 1, wingRows[0], gz - 1), true, "wing_shoulder_kept");

    // A staircase, not a diagonal: only the -x and -z faces place, so each step
    // out has to be followed by a step up rather than combined with it. Tier by
    // tier, not chain by chain — the y==7 chain's outermost voxel would occlude
    // the y==8 chain's next anchor if each row were finished in turn.
    //
    // The last step is a bare lift, so the tip clears the body's tier by three
    // rather than two. Two was enough for the occupancy asserts and not enough
    // for the render: under a yawed camera the body drew over the wing and the
    // upstroke read as a bird with no wings at all.
    builder.segment("wings_raise");
    for (int row : wingRows)
        builder.click(ivec3(lx - 1, row, gz - 2));
    for (int row : wingRows)
        builder.click(ivec3(lx - 2, row, gz - 2));
    for (int row : wingRows)
        builder.click(ivec3(lx - 2, row, gz - 3));
    for (int row : wingRows)
        builder.click(ivec3(lx - 3, row, gz - 3));
    for (int row : wingRows)
        builder.click(ivec3(lx - 3, row, gz - 4));
    const ivec3 raisedTip(lx - 3, wingRows[0], gz - 4);
    builder.expectVoxelColor(raisedTip, kBirdWingSwatch, "raised_tip_keeps_wing_swatch");
    builder.expectOccupancy(
        ivec3(mirrorX(raisedTip.x), raisedTip.y, raisedTip.z),
        true,
        "raised_tip_mirror"
    );

    // --- Step the frames and read each pose in place ------------------------
    // The two-frame positive fire. Each frame must hold its own wing pose AND
    // NOT the other's: a duplicate whose copy never diverged, or a step that
    // silently stayed put, passes the "present" half and fails the "absent" one.
    builder.segment("frame_back");
    builder.prevFrame();
    builder.expectOccupancy(levelTip, true, "frame0_holds_level_wing");
    builder.expectOccupancy(raisedTip, false, "frame0_has_no_raised_wing");
    builder.expectOccupancy(ivec3(lx, wingRows[0], gz - 1), true, "frame0_body_intact");
    // The pool's active mask must have followed the swap. It is the copy the
    // compact shader reads, and it is pool state rather than voxel-record
    // state, so a frame load that writes the raw span without resyncing leaves
    // it on the departing frame — every alpha check above still passes while
    // the arriving pose renders as the one it replaced. These two are the
    // positive fire for that resync.
    builder.expectPoolActive(levelTip, true, "frame0_pool_mask_holds_level_wing");
    builder.expectPoolActive(raisedTip, false, "frame0_pool_mask_drops_raised_wing");

    builder.segment("frame_forward");
    builder.nextFrame();
    builder.expectOccupancy(raisedTip, true, "frame1_holds_raised_wing");
    builder.expectOccupancy(levelTip, false, "frame1_has_no_level_wing");
    builder.expectOccupancy(ivec3(lx, wingRows[0], gz - 1), true, "frame1_body_intact");
    builder.expectPoolActive(raisedTip, true, "frame1_pool_mask_holds_raised_wing");
    builder.expectPoolActive(levelTip, false, "frame1_pool_mask_drops_level_wing");

    // --- FPS: drag the ANIM panel slider to a chosen, non-default rate ------
    // Every earlier entity leaves the editor's default (12) untouched, so the
    // FPS write path has no session coverage at all. dragGuiSlider is the
    // first gesture aimed at a slider rather than a click/checkbox widget;
    // the positive fire is expectSliderValue reading the live widget back —
    // a drag that missed the track would leave the default in place instead.
    builder.segment("set_fps");
    builder.dragGuiSlider(
        IRVoxelEditor::kFpsSliderGeometry,
        IRVoxelEditor::kFpsSliderMinValue,
        IRVoxelEditor::kFpsSliderMaxValue,
        kBirdFps
    );
    builder.expectSliderValue(SliderTarget::FPS, kBirdFps, 0.5f, "fps_dragged_to_target");

    // --- Save + reload round-trip -------------------------------------------
    // Ctrl+S writes one .vxs per frame; the reload reads both back, so the
    // round-trip check covers the multi-frame path the single-frame entities
    // never exercised.
    builder.segment("save");
    builder.save();
    builder.expectOccupancy(raisedTip, true, "scene_intact_after_save");

    builder.segment("reload");
    builder.reload();
    builder.expectOccupancy(ivec3(lx, bodyHiY, gz - 2), true, "head_survives_reload");
    builder.expectOccupancy(ivec3(mirrorX(lx), bodyLoY, gz), true, "belly_mirror_survives_reload");

    return builder.finish();
}

// Trunk and foliage colours, as palette-grid indices (palette.hpp).
inline constexpr int kTreeTrunkSwatch = 14;  // brown
inline constexpr int kTreeFoliageSwatch = 3; // green

// How many tiers the tree stands: a 2x2 trunk carved out of a 4x4 column, then
// a 4x4 canopy left solid on top. Both bound the scene the tree fits in, so the
// precondition derives from them rather than restating literals.
inline constexpr int kTreeTrunkTiers = 16;
inline constexpr int kTreeCanopyTiers = 6;

// The tree — the taller-than-wide case, authored at `--scene-size 16 16 26`.
// A 22-tier column on a 4x4 root pad, carved down to a 2x2 trunk for its lower
// 16 tiers so a 4x4 canopy is left standing on top, with four foliage bumps
// hung off the canopy's sides and its top corners rounded off.
//
// Additive-then-subtractive, and that order is forced rather than stylistic.
// The picker exposes only a voxel's -x / -y / -z faces, so every placement
// grows from an anchor that already exists: a canopy wider than what holds it
// up cannot be drawn in mid-air, and nothing can be drawn BELOW standing
// geometry at all. Growing the full 4x4 column off the root pad and then
// removing the trunk's shell is the shape the tool set actually affords (see
// docs/design/editor-authoring-friction.md).
//
// The carve is two erase drags, not thirty-two. An erase drag targets the
// voxels it HITS, and in a 4x4 column every shell cell is hit directly (a cell
// is occluded only when the cell one step along the (1,1,1) march is filled,
// which for a 4-wide column means only its 2x2 core is hidden) — so one drag
// can span the trunk's whole height in a single gesture. That the core is
// exactly what the recipe wants to KEEP is what makes the column width load-
// bearing: at 6x6 the ring would need peeling one shell at a time.
inline Recipe buildTree(IRMath::ivec3 sceneSize, IRMath::vec3 sceneOrigin) {
    using IRMath::ivec3;
    Builder builder("tree", sceneSize, sceneOrigin);

    const int gz = sceneSize.z - 1; // seeded ground plane (local z)
    const int cx = sceneSize.x / 2; // X mirror plane sits between cx-1 and cx
    const int cy = sceneSize.y / 2;
    const auto mirrorX = [&](int x) { return sceneSize.x - 1 - x; };
    const auto mirrorY = [&](int y) { return sceneSize.y - 1 - y; };

    // The authored quadrant of the 4x4 column: the X+Y mirrors turn
    // [loX,cx-1] x [loY,cy-1] into [loX, mirrorX(loX)] x [loY, mirrorY(loY)].
    const int loX = cx - 2;
    const int loY = cy - 2;
    const int coreX = cx - 1; // the 2x2 trunk's quadrant cell
    const int coreY = cy - 1;
    const int trunkBottomZ = gz - 1;
    const int trunkTopZ = gz - kTreeTrunkTiers;
    const int canopyTopZ = trunkTopZ - kTreeCanopyTiers;

    // A scene too short clips the canopy and a scene too narrow clips the
    // foliage bumps; either authors a different tree and saves it anyway,
    // so refuse rather than scale down silently.
    if (loX < 2 || loY < 1 || canopyTopZ < 1) {
        builder.recordError(
            "tree needs a scene at least 8 x 6 x " +
            std::to_string(kTreeTrunkTiers + kTreeCanopyTiers + 3) + "; got " +
            std::to_string(sceneSize.x) + " x " + std::to_string(sceneSize.y) + " x " +
            std::to_string(sceneSize.z)
        );
        return builder.finish();
    }

    // --- Clear the seeded slab down to the 4x4 root pad ---------------------
    // Two erase drags under the X+Y mirrors clear all four quadrants of the
    // plane. Runs first, while the plane is flat and every corner face
    // is exposed.
    builder.segment("clear_ground");
    builder.enableSymmetry(true, true, false);
    builder.toggleEraseMode();
    builder.dragBox(ivec3(0, 0, gz), ivec3(cx - 1, loY - 1, gz));   // low-y strip
    builder.dragBox(ivec3(0, loY, gz), ivec3(loX - 1, cy - 1, gz)); // low-x strip
    builder.toggleEraseMode();
    builder.expectOccupancy(ivec3(loX, loY, gz), true, "root_pad_corner_kept");
    builder.expectOccupancy(ivec3(mirrorX(loX), mirrorY(loY), gz), true, "root_pad_mirror_kept");
    builder.expectOccupancy(ivec3(loX - 1, coreY, gz), false, "root_pad_side_cleared");
    builder.expectOccupancy(ivec3(0, 0, gz), false, "ground_corner_lo_cleared");
    builder.expectOccupancy(
        ivec3(sceneSize.x - 1, sceneSize.y - 1, gz),
        false,
        "ground_corner_hi_cleared"
    );

    // --- Grow the 4x4 column, one tier per drag -----------------------------
    // A drag cannot span z: its far corner would have to be aimed at a face
    // that only exists once the tier below it is placed. So the column is a
    // tier-per-gesture climb, each anchored on the -z face of the one beneath.
    builder.segment("trunk_column");
    builder.selectPaletteSwatch(kTreeTrunkSwatch);
    for (int z = trunkBottomZ; z >= trunkTopZ; --z)
        builder.dragBox(ivec3(loX, loY, z), ivec3(coreX, coreY, z));
    builder
        .expectVoxelColor(ivec3(coreX, coreY, trunkTopZ), kTreeTrunkSwatch, "trunk_takes_swatch");
    builder.expectOccupancy(
        ivec3(mirrorX(loX), mirrorY(loY), trunkTopZ),
        true,
        "column_top_mirror_filled"
    );
    builder.expectOccupancy(ivec3(loX, loY, canopyTopZ), false, "canopy_space_still_empty");

    // --- Canopy: the same column, continued on its own layer in green -------
    builder.addLayer();
    builder.segment("canopy");
    builder.selectPaletteSwatch(kTreeFoliageSwatch);
    for (int z = trunkTopZ - 1; z >= canopyTopZ; --z)
        builder.dragBox(ivec3(loX, loY, z), ivec3(coreX, coreY, z));
    builder.expectVoxelColor(
        ivec3(coreX, coreY, canopyTopZ),
        kTreeFoliageSwatch,
        "canopy_takes_swatch"
    );
    // The discriminator for the second swatch click: the trunk keeps its own
    // colour, so picking green changed what the next edit paints rather than
    // repainting the column.
    builder.expectVoxelColor(
        ivec3(coreX, coreY, trunkTopZ),
        kTreeTrunkSwatch,
        "trunk_keeps_its_swatch"
    );
    builder.expectOccupancy(ivec3(mirrorX(loX), loY, canopyTopZ), true, "canopy_mirror_filled");

    // --- Carve the trunk out of the column's lower tiers --------------------
    // Two erase drags spanning the trunk's full height; the mirrors turn them
    // into the whole ring, leaving the 2x2 core. The canopy tiers are above the
    // drags' z range and stay solid.
    builder.segment("carve_trunk");
    builder.toggleEraseMode();
    builder.dragBox(ivec3(loX, loY, trunkBottomZ), ivec3(loX, coreY, trunkTopZ));
    builder.dragBox(ivec3(coreX, loY, trunkBottomZ), ivec3(coreX, loY, trunkTopZ));
    builder.toggleEraseMode();
    // The ring is gone on both sides of both mirror planes, the core survives
    // its whole height, and the canopy above the carve is untouched.
    builder.expectOccupancy(ivec3(loX, loY, gz - 3), false, "trunk_ring_carved");
    builder.expectOccupancy(
        ivec3(mirrorX(loX), mirrorY(loY), gz - 3),
        false,
        "trunk_ring_mirror_carved"
    );
    builder.expectOccupancy(ivec3(coreX, loY, gz - 3), false, "trunk_ring_edge_carved");
    builder.expectOccupancy(ivec3(coreX, coreY, gz - 3), true, "trunk_core_kept");
    builder
        .expectOccupancy(ivec3(mirrorX(coreX), coreY, trunkTopZ), true, "trunk_core_mirror_kept");
    builder.expectOccupancy(ivec3(loX, loY, trunkTopZ - 1), true, "canopy_survives_carve");
    builder.expectOccupancy(ivec3(loX, loY, gz), true, "root_pad_survives_carve");

    // --- Foliage bumps + rounded crown --------------------------------------
    // Four bumps hung off the canopy's -x face (one per mirror quadrant), then
    // the crown's corners knocked off, so the canopy does not read as a box.
    builder.segment("foliage_clusters");
    builder.selectPaletteSwatch(kTreeFoliageSwatch);
    const int bumpZ = canopyTopZ + 2;
    builder.click(ivec3(loX - 1, loY, bumpZ));
    builder.click(ivec3(loX - 1, coreY, bumpZ));
    builder.expectOccupancy(ivec3(loX - 1, loY, bumpZ), true, "foliage_bump_placed");
    builder.expectOccupancy(
        ivec3(mirrorX(loX - 1), mirrorY(loY), bumpZ),
        true,
        "foliage_bump_mirror_placed"
    );

    builder.segment("crown_round");
    builder.toggleEraseMode();
    builder.click(ivec3(loX, loY, canopyTopZ));
    builder.toggleEraseMode();
    builder.expectOccupancy(ivec3(loX, loY, canopyTopZ), false, "crown_corner_carved");
    builder.expectOccupancy(
        ivec3(mirrorX(loX), mirrorY(loY), canopyTopZ),
        false,
        "crown_corner_mirror_carved"
    );
    builder.expectOccupancy(ivec3(coreX, coreY, canopyTopZ), true, "crown_centre_kept");

    // --- Save + reload round-trip -------------------------------------------
    builder.segment("save");
    builder.save();
    builder.expectOccupancy(ivec3(coreX, coreY, trunkTopZ), true, "scene_intact_after_save");

    builder.segment("reload");
    builder.reload();
    builder.expectOccupancy(ivec3(coreX, coreY, gz - 3), true, "trunk_survives_reload");
    builder.expectOccupancy(ivec3(loX, loY, gz - 3), false, "carve_survives_reload");
    builder
        .expectOccupancy(ivec3(mirrorX(loX - 1), loY, bumpZ), true, "foliage_bump_survives_reload");

    return builder.finish();
}

inline void applyModuleRecipe(Builder &builder, const ModuleSessionSpec &recipe) {
    std::vector<std::pair<std::string, float>> values;
    for (const ModuleSessionSpec::ParamValue &value : recipe.values_)
        values.emplace_back(value.name_, value.value_);
    builder.applyRecipe(recipe.recipe_, values);
}

inline Recipe buildModuleLoaded(
    IRMath::ivec3 sceneSize,
    IRMath::vec3 sceneOrigin,
    const ModuleSessionSpec &spec,
    const ModuleSessionView *moduleView
) {
    Builder builder("module_loaded", sceneSize, sceneOrigin, moduleView);
    for (const std::string &error : spec.errors_)
        builder.recordError(error);
    if (!spec.errors_.empty())
        return builder.finish();

    builder.segment("registry");
    for (const ModuleSessionSpec::Component &component : spec.components_) {
        builder.expectComponentRegistered(
            component.name_,
            component.fieldCount_,
            "component_registered_" + component.name_
        );
    }

    builder.segment("panel");
    for (const ModuleSessionSpec::Panel &panel : spec.panels_)
        builder.expectPanelLabel(panel.name_, panel.label_, "panel_label_" + panel.name_);

    // Positive fire: the recipe's cells are empty before Apply.
    builder.segment("recipe_arm");
    for (const IRMath::ivec3 &cell : spec.appliedCells_)
        builder.expectOccupancy(cell, false, "recipe_cell_empty_before_apply");

    builder.segment("recipe_apply");
    applyModuleRecipe(builder, spec);
    for (const IRMath::ivec3 &cell : spec.appliedCells_)
        builder.expectOccupancy(cell, true, "recipe_cell_filled");
    for (const IRMath::ivec3 &cell : spec.defaultOnlyCells_)
        builder.expectOccupancy(cell, false, "recipe_default_only_cell_empty");

    // Apply is one stroke, so one Ctrl+Z empties every cell it wrote.
    builder.segment("undo");
    builder.chordKey(IRInput::kKeyButtonLeftControl, IRInput::kKeyButtonZ);
    for (const IRMath::ivec3 &cell : spec.appliedCells_)
        builder.expectOccupancy(cell, false, "recipe_cell_empty_after_undo");

    return builder.finish();
}

inline Recipe buildComponentAttach(
    IRMath::ivec3 sceneSize,
    IRMath::vec3 sceneOrigin,
    const ComponentAttachSpec &spec,
    const ModuleSessionView *moduleView
) {
    Builder builder(spec.session_, sceneSize, sceneOrigin, moduleView);
    for (const std::string &error : spec.errors_)
        builder.recordError(error);
    if (!spec.errors_.empty())
        return builder.finish();

    builder.segment("enter_entity_scene");
    builder.addVoxelPart();
    builder.expectComponentValue(
        0,
        spec.component_,
        spec.field_,
        std::nullopt,
        true,
        "component_absent_before_attach"
    );

    builder.segment("attach");
    builder.attachComponent(spec.component_);
    builder.expectComponentValue(
        0,
        spec.component_,
        spec.field_,
        spec.default_,
        true,
        "component_default_after_attach"
    );

    builder.segment("set_field");
    builder.setComponentField(spec.component_, spec.field_, spec.typedText_);
    builder.expectComponentValue(
        0,
        spec.component_,
        spec.field_,
        spec.value_,
        true,
        "component_field_set"
    );

    builder.segment("array_copy");
    builder.applyRadialArray(2);
    builder.expectComponentValue(
        1,
        spec.component_,
        spec.field_,
        spec.value_,
        true,
        "first_array_copy_keeps_component"
    );
    builder.expectComponentValue(
        2,
        spec.component_,
        spec.field_,
        spec.value_,
        true,
        "second_array_copy_keeps_component"
    );

    builder.segment("save");
    builder.save();
    builder.segment("clear");
    builder.clearEntityScene();
    builder.segment("reload");
    builder.reload();
    builder.expectComponentValue(
        0,
        spec.component_,
        spec.field_,
        spec.value_,
        true,
        "component_value_survives_reload"
    );
    builder.expectComponentValue(
        0,
        spec.component_,
        spec.field_,
        spec.default_,
        false,
        "component_default_absent_after_reload"
    );
    builder.expectComponentValue(
        1,
        spec.component_,
        spec.field_,
        spec.value_,
        true,
        "first_array_copy_component_survives_reload"
    );
    builder.expectComponentValue(
        2,
        spec.component_,
        spec.field_,
        spec.value_,
        true,
        "second_array_copy_component_survives_reload"
    );
    return builder.finish();
}

inline Recipe buildCompositeProof(
    IRMath::ivec3 sceneSize,
    IRMath::vec3 sceneOrigin,
    const CompositeProofSpec &spec,
    const ModuleSessionView *moduleView
) {
    constexpr IRMath::ivec3 kSize = kCompositeProofPartSize;
    Builder builder("composite_proof", sceneSize, sceneOrigin, moduleView);
    for (const std::string &error : spec.errors_)
        builder.recordError(error);
    if (!spec.errors_.empty())
        return builder.finish();

    constexpr int kStem = 0;
    constexpr int kBlob = 1;
    constexpr int kFrame = 2;
    constexpr int kCopies = 6;
    constexpr int kFirstCopy = kFrame + 1;
    constexpr int kLastCopy = kFrame + kCopies;
    constexpr int kParts = kLastCopy + 1;
    constexpr float kCopyYawDegrees = 60.0f;
    // COPY YAW applies whole degrees, so a copy is off its turn by float
    // error alone; a drag that lands a trixel off is 3 degrees a copy.
    constexpr float kYawToleranceDegrees = 0.01f;
    constexpr int kFollowsZoom = -1;
    using IRComponents::EntityAnchor;
    using IRComponents::RotationMode;

    const IRMath::ivec3 center(kSize.x / 2, kSize.y / 2, kSize.z / 2);
    const auto holds = [](const std::vector<IRMath::ivec3> &cells, IRMath::ivec3 cell) {
        return std::find(cells.begin(), cells.end(), cell) != cells.end();
    };
    const bool stemReachesCentre = holds(spec.stem_.appliedCells_, center);
    const bool frameRingsCentre = !holds(spec.frame_.appliedCells_, center);
    if (!stemReachesCentre)
        builder.recordError("compositeProof.stem must fill the part's centre cell");
    if (!frameRingsCentre)
        builder.recordError("compositeProof.frame must leave the part's centre cell empty");
    if (!stemReachesCentre || !frameRingsCentre)
        return builder.finish();
    const IRMath::ivec3 frameRim = spec.frame_.appliedCells_.front();
    // Radius 2.14 puts the sphere's surface threshold midway between the
    // cells at squared distance 6 and 8, so a slider landing a trixel off
    // bakes the same cells: the blob reaches two cells out along each axis.
    constexpr float kBlobRadius = 2.14f;
    constexpr int kBlobSwatch = 3;
    const IRMath::ivec3 blobTop = center + IRMath::ivec3(0, 0, -2);
    const IRMath::ivec3 blobEdge = center + IRMath::ivec3(2, 1, 1);
    const IRMath::ivec3 blobCorner = center + IRMath::ivec3(2, 2, 0);
    const IRMath::vec3 pivot = partPivot(kSize, deriveSceneOrigin(kSize));

    builder.segment("stem_part");
    builder.setPartSize(kSize);
    builder.addVoxelPart();
    builder.expectPartExtent(kStem, kSize, "stem_part_at_proof_size");
    builder.expectPartAuthoredCount(kStem, 0, "stem_part_starts_clear");

    builder.segment("stem");
    applyModuleRecipe(builder, spec.stem_);
    for (const IRMath::ivec3 &cell : spec.stem_.appliedCells_)
        builder.expectPartOccupancy(kStem, cell, true, "stem_cell_filled");
    for (const IRMath::ivec3 &cell : spec.stem_.defaultOnlyCells_)
        builder.expectPartOccupancy(kStem, cell, false, "stem_default_only_cell_empty");
    builder.expectPartAuthoredCount(
        kStem,
        static_cast<int>(spec.stem_.appliedCells_.size()),
        "stem_is_the_recipe_alone"
    );

    builder.segment("blob");
    builder.addVoxelPart();
    builder.selectPaletteSwatch(kBlobSwatch);
    builder.bakeSphere(kBlobRadius);
    builder.expectPartOccupancy(kBlob, center, true, "blob_centre_filled");
    builder.expectPartOccupancy(kBlob, blobTop, true, "blob_top_filled");
    builder.expectPartOccupancy(kBlob, blobEdge, true, "blob_edge_filled");
    builder.expectPartOccupancy(kBlob, blobCorner, false, "blob_corner_empty");

    builder.segment("blob_band");
    builder.dragLodSlider(SliderTarget::LOD_FINE, 3);
    builder.expectPartGated(kBlob, true, kFollowsZoom, "blob_gated_at_zoom_tier");
    builder.expectPartGated(kStem, false, kFollowsZoom, "stem_drawn_at_zoom_tier");

    builder.segment("frame_part");
    builder.addVoxelPart();
    builder.expectPartAuthoredCount(kFrame, 0, "frame_part_starts_clear");
    builder.expectPartSpinRate(kFrame, kCompositeProofSpinRate, false, "frame_has_no_spin_yet");

    builder.segment("frame");
    applyModuleRecipe(builder, spec.frame_);
    builder.expectPartOccupancy(kFrame, frameRim, true, "frame_rim_filled");
    builder.expectPartOccupancy(kFrame, center, false, "frame_centre_empty");
    for (const IRMath::ivec3 &cell : spec.frame_.defaultOnlyCells_)
        builder.expectPartOccupancy(kFrame, cell, false, "frame_default_only_cell_empty");
    builder.expectPartAuthoredCount(
        kFrame,
        static_cast<int>(spec.frame_.appliedCells_.size()),
        "frame_is_the_recipe_alone"
    );

    builder.segment("frame_band");
    builder.dragLodSlider(SliderTarget::LOD_COARSE, 2);
    builder.expectPartGated(kFrame, false, kFollowsZoom, "frame_drawn_at_zoom_tier");

    builder.segment("frame_spin_attach");
    builder.attachComponent(kCompositeProofSpinComponent);
    builder.expectPartSpinRate(kFrame, 0.0f, true, "attach_gives_the_default_spin");

    builder.segment("frame_spin_rate");
    builder.setComponentOverrides(kCompositeProofSpinComponent, kCompositeProofSpinLiteral);
    builder.expectPartSpinRate(kFrame, kCompositeProofSpinRate, true, "frame_spin_rate_typed");
    builder.expectPartCount(kFrame + 1, "typing_adds_no_part");

    builder.segment("array");
    builder.applyRadialArray(kCopies, kArrayDefaultRadius, static_cast<int>(kCopyYawDegrees));
    builder.expectPartCount(kParts, "nine_parts");
    builder.expectPartTransform(kFrame, pivot, 0.001f, true, "source_frame_stays_at_the_pivot");
    builder.expectPartYaw(kFrame, 0.0f, 0.001f, "source_frame_unturned");
    for (int copy = 0; copy < kCopies; ++copy) {
        const float angle = IRMath::kTwoPi * static_cast<float>(copy) / static_cast<float>(kCopies);
        const std::string suffix = std::to_string(copy);
        builder.expectPartTransform(
            kFirstCopy + copy,
            pivot + IRMath::vec3(4.0f * IRMath::cos(angle), 4.0f * IRMath::sin(angle), 0.0f),
            0.25f,
            true,
            "copy_on_the_ring_" + suffix
        );
        builder.expectPartYaw(
            kFirstCopy + copy,
            kCopyYawDegrees * static_cast<float>(copy),
            kYawToleranceDegrees,
            "copy_turned_" + suffix
        );
    }
    builder.expectPartSpinRate(kLastCopy, kCompositeProofSpinRate, true, "copy_keeps_the_spin");
    builder.expectPartAnchor(kLastCopy, EntityAnchor::CENTER, "copy_is_center");
    builder.expectPartGated(kLastCopy, false, kFollowsZoom, "copy_drawn_at_zoom_tier");
    builder.expectRotationMode(kLastCopy, RotationMode::GRID, "copy_is_grid");
    builder.expectPartOccupancy(kFirstCopy, frameRim, true, "unturned_copy_keeps_the_rim");

    builder.segment("coarse_tier");
    builder.dragLodSlider(SliderTarget::LOD_TIER, 4);
    builder.expectPartGated(kStem, false, 4, "stem_drawn_at_tier4");
    builder.expectPartGated(kBlob, false, 4, "blob_drawn_at_tier4");
    builder.expectPartGated(kFrame, true, 4, "frame_gated_at_tier4");
    builder.expectPartGated(kLastCopy, true, 4, "copy_gated_at_tier4");

    builder.segment("fine_tier");
    builder.dragLodSlider(SliderTarget::LOD_TIER, 0);
    builder.expectPartGated(kStem, false, 0, "stem_drawn_at_tier0");
    builder.expectPartGated(kBlob, true, 0, "blob_gated_at_tier0");
    builder.expectPartGated(kFrame, false, 0, "frame_drawn_at_tier0");
    builder.expectPartGated(kLastCopy, false, 0, "copy_drawn_at_tier0");

    builder.segment("follow_zoom");
    builder.toggleLodFollowZoom();
    builder.expectPartGated(kBlob, true, kFollowsZoom, "blob_follows_zoom_tier");

    builder.segment("save");
    builder.save();
    builder.expectManifestContains("anchor = 1,", "manifest_states_center_anchor");
    builder.expectManifestContains("lod = { fine = 3, coarse = 4 }", "blob_band_saved");
    builder.expectManifestContains("lod = { fine = 0, coarse = 2 }", "frame_band_saved");
    builder.expectManifestContains(
        std::string(kCompositeProofSpinComponent) + " = " + kCompositeProofSpinLiteral,
        "frame_spin_saved"
    );
    builder.expectManifestContains("id = \"part_8\"", "ninth_part_saved");

    builder.segment("clear");
    builder.clearEntityScene();
    builder.expectPartCount(0, "scene_cleared");

    builder.segment("load");
    builder.reload();
    builder.expectPartCount(kParts, "nine_parts_reloaded");
    builder.expectPartOccupancy(kStem, center, true, "stem_top_reloaded");
    builder.expectPartOccupancy(kBlob, blobTop, true, "blob_reloaded");
    builder.expectPartOccupancy(kFrame, frameRim, true, "frame_rim_reloaded");
    builder.expectPartOccupancy(kFrame, center, false, "frame_centre_empty_reloaded");
    builder.expectPartAnchor(kFrame, EntityAnchor::CENTER, "frame_pivot_reloaded");
    builder.expectPartGated(kBlob, true, kFollowsZoom, "blob_band_reloaded");
    builder.expectPartGated(kFrame, false, kFollowsZoom, "frame_band_reloaded");
    builder.expectPartSpinRate(kFrame, kCompositeProofSpinRate, true, "frame_spin_reloaded");
    builder.expectPartSpinRate(kLastCopy, kCompositeProofSpinRate, true, "copy_spin_reloaded");
    builder.expectPartSpinRate(kBlob, kCompositeProofSpinRate, false, "blob_has_no_spin");
    builder.expectPartYaw(
        kLastCopy,
        kCopyYawDegrees * static_cast<float>(kCopies - 1),
        kYawToleranceDegrees,
        "copy_turn_reloaded"
    );
    return builder.finish();
}

} // namespace detail

// Build the named session's recipe against the live scene dimensions. Returns
// an empty (not-ok) recipe for Id::NONE so callers can treat "no session" and
// "unbuildable session" the same way.
inline Recipe build(
    Id id,
    IRMath::ivec3 sceneSize,
    IRMath::vec3 sceneOrigin,
    bool spatialView,
    const ModuleSessionSpec &moduleSpec,
    const ComponentAttachSpec &componentSpec,
    const CompositeProofSpec &proofSpec,
    const ModuleSessionView *moduleView
) {
    switch (id) {
    case Id::REGION_TOOLS:
        return buildRegionTools(sceneSize, sceneOrigin);
    case Id::WORKSPACE_RESTORE:
        return buildWorkspaceControls(true);
    case Id::WORKSPACE_CONTROLS:
        return buildWorkspaceControls();
    case Id::HELP_TEXT:
        return buildHelpText(sceneSize);
    case Id::SHAPES_WORKFLOW:
        return buildShapesWorkflow(sceneSize, sceneOrigin);
    case Id::SHAPES_ERASE:
        return buildShapesErase();
    case Id::MATERIAL_TOOLS:
        return buildMaterialTools(sceneSize, sceneOrigin);
    case Id::CAMERA_GESTURES:
        return buildCameraGestures();
    case Id::VIEWPORT_SCROLL:
        return buildViewportScroll();
    case Id::SPATIAL_NAVIGATION:
        return buildSpatialNavigation();
    case Id::LOD_WORKFLOW:
        return buildLodWorkflow();
    case Id::ARRAY_WORKFLOW:
        return buildArrayWorkflow();
    case Id::PALETTE_WORKFLOW:
        return buildPaletteWorkflow(sceneSize, sceneOrigin);
    case Id::CLICK_ORBIT:
        return buildClickOrbit(sceneSize);
    case Id::SCREEN_ALIGNMENT:
        return buildScreenAlignment();
    case Id::SHADOW_ROTATION:
        return buildShadowRotation();
    case Id::WORKAREA_FOCUS: {
        Builder builder("workarea_focus", sceneSize, sceneOrigin);
        const IRMath::vec2 focus(910, 69);
        const IRMath::vec2 local(700, 69);
        builder.segment("sculpt_focus");
        builder.clickGui({42, 43});
        builder.clickGui(focus);
        builder.segment("generate_focus");
        builder.clickGui({210, 43});
        builder.clickGui(focus);
        builder.segment("turned_focus");
        builder.tapKey(IRInput::kKeyButtonQ);
        builder.clickGui(focus);
        builder.segment("local_focus");
        builder.clickGui(local);
        builder.clickGui(focus);
        builder.segment("assembly_focus");
        builder.clickGui(local);
        builder.clickGui(focus);
        Recipe recipe = builder.finish();
        static constexpr WorkareaFocusCheck checks[] =
            {{false, false}, {false, false}, {false, true}, {true, false}, {false, false}};
        for (std::size_t i = 0; i < std::size(checks); ++i)
            recipe.segments_[i].assertions_.push_back(
                IRPrefab::GuiTest::predicate(
                    &evaluateWorkareaFocusCheck,
                    &checks[i],
                    "bounds_clear_visible_panels"
                )
            );
        return recipe;
    }
    case Id::MOTION_PREVIEW: {
        Builder builder("motion_preview", sceneSize, sceneOrigin);
        const IRMath::vec2 previewButton(806, 69);
        const IRMath::vec2 stageCamera = -IRMath::pos3DtoPos2DIso(IRMath::vec3(305, 0, 0));
        builder.segment("open_preview");
        builder.clickGui(previewButton);
        builder.segment("step", kSessionZoom, stageCamera);
        builder.clickGui({95, 311});
        builder.segment("seek", kSessionZoom, stageCamera);
        builder.dragGuiSlider({{10, 280}, {228, 16}}, 0.0f, 600.0f, 60.0f);
        builder.segment("save_authored_pose", kSessionZoom, stageCamera);
        builder.tapKey(IRInput::kKeyButtonDelete);
        builder.chordKey(IRInput::kKeyButtonLeftControl, IRInput::kKeyButtonZ);
        builder.clickGui({286, 15});
        builder.clickGui({655, 229});
        builder.segment("cancel_overwrite_keeps_preview", kSessionZoom, stageCamera);
        builder.clickGui({366, 15});
        builder.tapKey(IRInput::kKeyButtonEscape);
        builder.segment("play", kSessionZoom, stageCamera);
        builder.clickGui({37, 311});
        builder.segment("pause", kSessionZoom, stageCamera);
        builder.clickGui({37, 311});
        builder.segment("reset", kSessionZoom, stageCamera);
        builder.clickGui({153, 311});
        builder.segment("done", kSessionZoom, stageCamera);
        builder.clickGui({211, 311});
        builder.segment("reopen_authored_pose");
        builder.clickGui({446, 15});
        builder.segment("escape_returns_to_authoring");
        builder.clickGui(previewButton);
        builder.tapKey(IRInput::kKeyButtonEscape);
        Recipe recipe = builder.finish();
        static constexpr MotionPreviewCheck checks[] = {
            {true, 0, 0, false, false, true},
            {true, 1, 1, false},
            {true, 57, 63, false},
            {true, 57, 63, true},
            {true, 57, 63, true},
            {true, 64, 600, true, true},
            {true, 64, 600, true},
            {true, 0, 0, true},
            {false, 0, 0, true},
            {false, 0, 0, true},
            {false, 0, 0, true}
        };
        for (std::size_t i = 0; i < std::size(checks); ++i)
            recipe.segments_[i].assertions_.push_back(
                IRPrefab::GuiTest::predicate(
                    &evaluateMotionPreviewCheck,
                    &checks[i],
                    "preview_never_changes_authored_document"
                )
            );
        return recipe;
    }

    case Id::LOCAL_CANVAS: {
        Builder builder("local_canvas", sceneSize, sceneOrigin);
        const IRMath::vec3 origin(291, 0, 0);
        const IRMath::vec2 stageCamera = -IRMath::pos3DtoPos2DIso(origin + IRMath::vec3(2));
        const auto button = IRMath::vec2(700, 69);
        builder.segment("open_rotated_child");
        builder.clickGui(button);
        builder.segment("draw_local_cells", kSessionZoom, stageCamera);
        builder.clickGui(sculptButtonCenter(0));
        builder.dragWorld(origin + IRMath::vec3(1, 2, 4.5f), origin + IRMath::vec3(3, 2, 4.5f));
        builder.segment("undo_local_stroke", kSessionZoom, stageCamera);
        builder.chordKey(IRInput::kKeyButtonLeftControl, IRInput::kKeyButtonZ);
        builder.segment("redo_local_stroke", kSessionZoom, stageCamera);
        builder.chordKey(IRInput::kKeyButtonLeftControl, IRInput::kKeyButtonY);
        builder.segment("save_while_editing", kSessionZoom, stageCamera);
        builder.save();
        builder.expectPartCount(2, "proxy_is_not_an_authored_part");
        builder.expectManifestContains("parent = \"part_0\"", "source_parent_saved");
        builder.segment("done_editing", kSessionZoom, stageCamera);
        builder.clickGui(button);
        builder.segment("reopen_original_assembly");
        builder.reload();
        builder.expectPartCount(2, "only_authored_parts_reload");
        Recipe recipe = builder.finish();
        static constexpr LocalCanvasCheck checks[] = {
            {true, false},
            {true, true},
            {true, false},
            {true, true},
            {true, true},
            {false, true},
            {false, true}
        };
        for (std::size_t i = 0; i < std::size(checks); ++i)
            recipe.segments_[i].assertions_.push_back(
                IRPrefab::GuiTest::predicate(
                    &evaluateLocalCanvasCheck,
                    &checks[i],
                    "local_edit_preserves_placement"
                )
            );
        return recipe;
    }
    case Id::HIERARCHY_WORKFLOW: {
        Builder builder("hierarchy_workflow", sceneSize, sceneOrigin);
        const auto chooseOtherParent = [&]() {
            builder.clickGui(
                IRMath::vec2(kHierarchyParentPos) + IRMath::vec2(kHierarchyParentSize) * 0.5f
            );
            builder.clickGui(
                IRMath::vec2(kHierarchyParentPos) +
                IRMath::vec2(40.0f, kHierarchyParentSize.y + kHierarchyParentItemHeight * 1.5f)
            );
            builder.clickGui(
                IRMath::vec2(kHierarchyAttachPos) + IRMath::vec2(kHierarchyAttachSize) * 0.5f
            );
        };
        builder.segment("parts");
        builder.addVoxelPart();
        builder.addVoxelPart();
        builder.expectPartCount(2, "two_local_parts");
        builder.segment("attach");
        chooseOtherParent();
        builder.expectPartTransform(
            1,
            IRMath::vec3(0),
            0.001f,
            true,
            "child_pose_is_relative_to_parent"
        );
        builder.save();
        builder.expectManifestContains("prefab_version = 3", "nested_schema");
        builder.expectManifestContains("parent = \"part_0\"", "parent_saved");
        builder.segment("undo");
        builder.chordKey(IRInput::kKeyButtonLeftControl, IRInput::kKeyButtonZ);
        builder.expectPartTransform(
            1,
            detail::partPivot(sceneSize, sceneOrigin),
            0.001f,
            true,
            "undo_restores_root_pose"
        );
        builder.save();
        builder.expectManifestOmits("parent =", "undo_detaches");
        builder.segment("redo");
        builder.chordKey(IRInput::kKeyButtonLeftControl, IRInput::kKeyButtonY);
        builder.save();
        builder.expectManifestContains("parent = \"part_0\"", "redo_restores_parent");
        builder.segment("reject_cycle");
        builder.nextPart();
        chooseOtherParent();
        builder.save();
        builder.expectManifestOmits("parent = \"part_1\"", "cycle_does_not_mutate_parent");
        builder.expectManifestContains("parent = \"part_0\"", "cycle_preserves_child");
        builder.segment("remove_parent");
        builder.removeSelectedPart();
        builder.expectPartCount(1, "removing_parent_preserves_child");
        builder.expectPartTransform(
            0,
            detail::partPivot(sceneSize, sceneOrigin),
            0.001f,
            true,
            "orphan_keeps_world_pose"
        );
        builder.segment("undo_remove");
        builder.undoRemovedPart();
        builder.save();
        builder.expectPartCount(2, "undo_restores_parent");
        builder.expectManifestContains("parent = \"part_0\"", "undo_restores_child_link");
        builder.segment("lod");
        builder.dragLodSlider(SliderTarget::LOD_COARSE, 2);
        builder.expectSliderValue(SliderTarget::LOD_COARSE, 2.0f, 0.01f, "lod_changed");
        builder.segment("lod_undo");
        builder.chordKey(IRInput::kKeyButtonLeftControl, IRInput::kKeyButtonZ);
        builder.expectSliderValue(SliderTarget::LOD_COARSE, 4.0f, 0.01f, "lod_undo_restores_band");
        builder.segment("clear");
        builder.clearEntityScene();
        builder.segment("reload");
        builder.reload();
        builder.save();
        builder.expectPartCount(2, "nested_parts_reload");
        builder.expectManifestContains("parent = \"part_0\"", "parent_roundtrip");
        builder.expectPartTransform(1, IRMath::vec3(0), 0.001f, true, "child_local_pose_roundtrip");
        return builder.finish();
    }

    case Id::DOCUMENT_WORKFLOW: {
        Builder builder("document_workflow", sceneSize, sceneOrigin);
        const IRMath::ivec3 cell{3, 3, sceneSize.z - 2};
        const auto rename = [&](int oldLength, std::string_view name) {
            builder.clickGui({150, 15});
            builder.tapKey(IRInput::kKeyButtonEnd);
            for (int index = 0; index < oldLength; ++index)
                builder.tapKey(IRInput::kKeyButtonBackspace);
            builder.typeText({150, 15}, name);
        };
        constexpr auto primary =
            IRPlatform::kIsMacOS ? IRInput::kKeyButtonLeftSuper : IRInput::kKeyButtonLeftControl;
        builder.segment("shortcut_undo");
        builder.clickGui(sculptButtonCenter(0));
        builder.click(cell);
        builder.chordKey(primary, IRInput::kKeyButtonZ);
        builder.segment("shortcut_redo");
        builder.chordKey(IRInput::kKeyButtonLeftShift, primary, IRInput::kKeyButtonZ);
        builder.segment("overwrite_requires_decision");
        builder.chordKey(IRInput::kKeyButtonLeftShift, primary, IRInput::kKeyButtonS);
        builder.segment("cancel_preserves_unsaved_asset");
        builder.clickGui({531, 229});
        builder.segment("save_as_publishes_named_asset");
        builder.clickGui({366, 15});
        builder.clickGui({655, 229});
        builder.segment("new_guard_blocks_authoring");
        builder.tapKey(IRInput::kKeyButtonX);
        if constexpr (IRPlatform::kIsMacOS)
            builder.chordKey(primary, IRInput::kKeyButtonN);
        else
            builder.clickGui({526, 15});
        builder.chordKey(IRInput::kKeyButtonLeftControl, IRInput::kKeyButtonP);
        builder.segment("cancel_new_keeps_asset");
        builder.clickGui({531, 229});
        builder.segment("discard_new_starts_blank");
        builder.clickGui({526, 15});
        builder.clickGui({407, 229});
        builder.segment("open_restores_named_asset");
        builder.chordKey(primary, IRInput::kKeyButtonO);
        builder.segment("failed_open_keeps_current_data");
        rename(5, "missing");
        builder.tapKey(IRInput::kKeyButtonX);
        builder.clickGui({446, 15});
        builder.clickGui({407, 229});
        builder.segment("save_retries_current_identity");
        rename(7, "draft");
        builder.chordKey(primary, IRInput::kKeyButtonS);
        builder.segment("close_requests_confirmation");
        builder.tapKey(IRInput::kKeyButtonX);
        builder.tapKey(IRInput::kKeyButtonEscape);
        builder.segment("cancel_close_preserves_document");
        builder.clickGui({531, 229});
        builder.segment("save_changes_then_new");
        builder.clickGui({526, 15});
        builder.clickGui({283, 229});
        builder.segment("open_after_save_changes");
        builder.clickGui({446, 15});
        builder.segment("save_as_changes_identity");
        rename(5, "copy");
        builder.clickGui({366, 15});
        builder.clickGui({655, 229});
        builder.segment("untitled_save_can_recover_missing_name");
        builder.clickGui({526, 15});
        rename(4, "");
        builder.tapKey(IRInput::kKeyButtonX);
        builder.clickGui({526, 15});
        builder.clickGui({283, 229});
        builder.segment("name_pending_document_and_continue");
        builder.typeText({150, 15}, "rescue");
        builder.clickGui({283, 229});
        builder.clickGui({655, 229});
        builder.segment("open_rescued_document");
        builder.clickGui({446, 15});
        const IRMath::vec2 renameButton = IRMath::vec2(kSkeletonPanelPos) + IRMath::vec2(103, 81);
        builder.segment("rig_name_saved");
        builder.tapKey(IRInput::kKeyButtonJ);
        builder.tapKey(IRInput::kKeyButtonB);
        builder.typeText(kJointRenameInputCenter, "branch");
        builder.clickGui(renameButton);
        builder.save();
        builder.segment("rig_rename_marks_modified");
        builder.clickGui(kJointRenameInputCenter);
        builder.tapKey(IRInput::kKeyButtonEnd);
        for (int index = 0; index < 6; ++index)
            builder.tapKey(IRInput::kKeyButtonBackspace);
        builder.chordKey(primary, IRInput::kKeyButtonS);
        builder.typeText(kJointRenameInputCenter, "tip");
        builder.clickGui(renameButton);
        builder.segment("rig_rename_requires_decision");
        builder.clickGui({526, 15});
        builder.segment("rig_rename_saved_and_reloaded");
        builder.clickGui({531, 229});
        builder.save();
        builder.reload();
        builder.segment("prepare_composite_for_discard_crossing");
        builder.clickGui({526, 15});
        rename(6, "composite");
        builder.chordKey(IRInput::kKeyButtonLeftControl, IRInput::kKeyButtonP);
        builder.clickGui({366, 15});
        builder.clickGui({655, 229});
        builder.segment("discard_composite_to_single_restores_animation_controls");
        builder.chordKey(IRInput::kKeyButtonLeftControl, IRInput::kKeyButtonP);
        builder.clickGui({526, 15});
        builder.clickGui({407, 229});
        builder.segment("discard_single_to_composite_disables_animation_controls");
        builder.tapKey(IRInput::kKeyButtonX);
        builder.clickGui({446, 15});
        builder.clickGui({407, 229});
        builder.segment("platform_shortcuts_help");
        builder.tapKey(IRInput::kKeyButtonF1);
        Recipe recipe = builder.finish();
        recipe.segments_.back().assertions_.push_back(
            IRPrefab::GuiTest::predicate(
                &evaluateChordOverlayRows,
                nullptr,
                "rendered_platform_shortcut_rows"
            )
        );
        static constexpr DocumentWorkflowCheck checks[] = {
            {"", true, false, false, false, false},
            {"", true, false, false, false, true},
            {"", true, false, true, false, true},
            {"", true, false, false, false, true},
            {"draft", false, false, false, false, true},
            {"draft", true, true, false, false, true},
            {"draft", true, false, false, false, true},
            {"", false, false, false, false, false},
            {"draft", false, false, false, false, true},
            {"draft", true, false, false, true, true},
            {"draft", false, false, false, false, true},
            {"draft", true, true, false, false, true},
            {"draft", true, false, false, false, true},
            {"", false, false, false, false, false},
            {"draft", false, false, false, false, true},
            {"copy", false, false, false, false, true},
            {"", true, true, false, true, false},
            {"", false, false, false, false, false},
            {"rescue", false, false, false, false, false},
            {"rescue", false, false, false, false, false, "branch"},
            {"rescue", true, false, false, false, false, "tip"},
            {"rescue", true, true, false, false, false, "tip"},
            {"rescue", false, false, false, false, false, "tip"},
            {"composite", false, false, false, false, false, nullptr, true, true, true},
            {"", false, false, false, false, false, nullptr, false, false, true},
            {"composite", false, false, false, false, false, nullptr, true, true, true},
            {"composite", false, false, false, false, false, nullptr, true, true, true},
        };
        if (recipe.segments_.size() != std::size(checks)) {
            recipe.errors_.push_back("document workflow shot count mismatch");
            return recipe;
        }
        for (std::size_t index = 0; index < recipe.segments_.size(); ++index)
            recipe.segments_[index].assertions_.push_back(
                IRPrefab::GuiTest::predicate(
                    &evaluateDocumentWorkflowCheck,
                    &checks[index],
                    "document_state_and_voxel_preserved"
                )
            );
        return recipe;
    }

    case Id::SCULPT_SINGLE_SAVE: {
        // Keep the diagnostic single asset and its seeded floor. These raw world
        // drags do not depend on the builder's occupancy shadow after reload.
        Builder builder("sculpt_single_save", sceneSize, sceneOrigin);
        const int z = sceneSize.z - 2;
        const IRMath::ivec3 savedStart{3, 5, z};
        const IRMath::ivec3 savedEnd{7, 5, z};
        const IRMath::ivec3 switchedStart{3, 9, z};
        const IRMath::ivec3 switchedEnd{7, 9, z};
        const auto floorFace = [sceneOrigin](IRMath::ivec3 cell) {
            return sceneOrigin + IRMath::vec3(cell) + IRMath::vec3(0, 0, 0.5f);
        };
        builder.segment("held_save");
        builder.clickGui(sculptButtonCenter(0));
        builder.dragWorld(floorFace(savedStart), floorFace(savedEnd));
        builder.save();
        for (int x = savedStart.x; x <= savedEnd.x; ++x)
            builder
                .expectOccupancy({x, savedStart.y, z}, true, "held_save_cell_" + std::to_string(x));
        builder.expectPoolActive({5, 5, z}, true, "held_save_updates_pool");

        builder.segment("undo_saved_stroke");
        builder.chordKey(IRInput::kKeyButtonLeftControl, IRInput::kKeyButtonZ);
        builder.expectOccupancy({5, 5, z}, false, "save_committed_one_undoable_stroke");
        builder.segment("reload_saved_stroke");
        builder.reload();
        for (int x = savedStart.x; x <= savedEnd.x; ++x)
            builder.expectOccupancy(
                {x, savedStart.y, z},
                true,
                "held_save_reloads_cell_" + std::to_string(x)
            );
        builder.expectPoolActive({5, 5, z}, true, "saved_stroke_pool_reloads");

        builder.segment("duplicate_saved_frame");
        builder.duplicateFrame();
        builder.expectOccupancy({5, 5, z}, true, "duplicate_keeps_saved_stroke");
        builder.segment("return_to_source_frame");
        builder.prevFrame();
        builder.expectOccupancy({5, 9, z}, false, "source_second_row_starts_empty");

        builder.segment("held_frame_switch");
        builder.dragWorld(floorFace(switchedStart), floorFace(switchedEnd));
        builder.nextFrame();
        builder.expectOccupancy({5, 5, z}, true, "destination_keeps_its_own_stroke");
        builder.expectOccupancy({5, 9, z}, false, "switch_does_not_paint_destination_frame");
        builder.expectPoolActive({5, 9, z}, false, "destination_pool_stays_empty");

        builder.segment("verify_source_frame");
        builder.prevFrame();
        for (int x = switchedStart.x; x <= switchedEnd.x; ++x)
            builder.expectOccupancy(
                {x, switchedStart.y, z},
                true,
                "switch_commits_source_cell_" + std::to_string(x)
            );
        builder.expectPoolActive({5, 9, z}, true, "source_pool_keeps_committed_stroke");
        builder.segment("undo_source_stroke");
        builder.chordKey(IRInput::kKeyButtonLeftControl, IRInput::kKeyButtonZ);
        builder.expectOccupancy({5, 9, z}, false, "frame_switch_keeps_source_undo_context");
        builder.expectOccupancy({5, 5, z}, true, "source_undo_keeps_earlier_saved_stroke");
        builder.segment("redo_source_stroke");
        builder.chordKey(IRInput::kKeyButtonLeftControl, IRInput::kKeyButtonY);
        builder.expectOccupancy({5, 9, z}, true, "source_redo_restores_committed_stroke");
        builder.segment("verify_copy_frame");
        builder.nextFrame();
        builder.expectOccupancy({5, 9, z}, false, "source_history_does_not_change_copy");

        Recipe recipe = builder.finish();
        static constexpr AnimationBoundaryCheck checks[] = {
            {1, 0, false, false, true},
            {1, 0, false, false, true},
            {1, 0, false, false, true},
            {2, 1, false, false, true},
            {2, 0, false, false, true},
            {2, 1, false, false, true},
            {2, 0, false, false, true},
            {2, 0, false, false, true},
            {2, 0, false, false, true},
            {2, 1, false, false, true},
        };
        if (recipe.segments_.size() != std::size(checks)) {
            recipe.errors_.push_back("single-asset stroke fixture lost a shot boundary");
            return recipe;
        }
        for (std::size_t i = 0; i < recipe.segments_.size(); ++i) {
            auto &segment = recipe.segments_[i];
            segment.assertions_.push_back(
                IRPrefab::GuiTest::predicate(
                    &evaluateAnimationBoundaryCheck,
                    &checks[i],
                    "single_asset_frame_ownership"
                )
            );
            if (segment.label_ != recipe.name_ + "_held_save" &&
                segment.label_ != recipe.name_ + "_held_frame_switch")
                continue;
            // Keep the mouse down through Ctrl+S / Right-arrow. Both commands
            // must commit the in-flight brush before snapshotting the frame.
            // The only aims after this release are absent (keyboard events),
            // so moving it does not change any deferred aim indices.
            auto release = std::find_if(
                segment.events_.rbegin(),
                segment.events_.rend(),
                [](const IRVideo::GuiInputEvent &event) {
                    return event.type_ == IRVideo::GuiInputEvent::Type::RELEASE &&
                           event.button_ == IRInput::kMouseButtonLeft;
                }
            );
            if (release == segment.events_.rend()) {
                recipe.errors_.push_back("held single-asset gesture has no mouse release");
                continue;
            }
            IRVideo::GuiInputEvent deferred = *release;
            segment.events_.erase(std::next(release).base());
            deferred.frameOffset_ = segment.events_.back().frameOffset_ + 2;
            segment.events_.push_back(deferred);
        }
        return recipe;
    }

    case Id::SCULPT_WORKFLOW: {
        Builder builder("sculpt_workflow", sceneSize, sceneOrigin);
        const IRMath::ivec3 start{3, 5, sceneSize.z - 1};
        const IRMath::ivec3 end{11, 5, sceneSize.z - 1};
        const auto world = [&](IRMath::ivec3 cell) {
            return deriveSceneOrigin(sceneSize) + IRMath::vec3(cell);
        };
        const auto floorWorld = [&](IRMath::ivec3 cell) {
            return world(cell) + IRMath::vec3(0, 0, 0.5f);
        };
        builder.segment("empty_part");
        builder.addVoxelPart();
        builder.clickGui(sculptButtonCenter(0));
        builder.expectPartAuthoredCount(0, 0, "empty_part_needs_no_bake");

        builder.segment("hover_floor");
        builder.expectFillGhost(start, start, "hover_previews_first_voxel");
        builder.expectPartAuthoredCount(0, 0, "hover_does_not_write");

        builder.segment("bone_hover_suppressed");
        builder.tapKey(IRInput::kKeyButtonN);
        builder.expectNoFillGhost("bone_paint_has_no_stale_add_preview");
        builder.segment("bone_hover_restored");
        builder.tapKey(IRInput::kKeyButtonN);
        builder.expectFillGhost(start, start, "brush_preview_returns_after_bone_paint");
        builder.segment("class_hover_suppressed");
        builder.tapKey(IRInput::kKeyButtonU);
        builder.expectNoFillGhost("class_paint_has_no_stale_add_preview");
        builder.segment("class_hover_restored");
        builder.tapKey(IRInput::kKeyButtonU);
        builder.expectFillGhost(start, start, "brush_preview_returns_after_class_paint");

        builder.segment("continuous");
        builder.dragWorld(floorWorld(start), floorWorld(end));
        for (int x = start.x; x <= end.x; ++x) {
            builder
                .expectOccupancy({x, start.y, start.z}, true, "stroke_cell_" + std::to_string(x));
            builder
                .expectPoolActive({x, start.y, start.z}, true, "stroke_pool_" + std::to_string(x));
        }
        builder.expectPartAuthoredCount(0, 9, "stroke_does_not_stack_on_itself");
        builder.segment("undo");
        builder.clickGui(sculptButtonCenter(6));
        builder.expectPartAuthoredCount(0, 0, "one_undo_removes_whole_stroke");
        builder.segment("redo");
        builder.clickGui(sculptButtonCenter(7));
        builder.expectPartAuthoredCount(0, 9, "redo_restores_whole_stroke");

        builder.segment("paint");
        builder.selectPaletteSwatch(4);
        builder.clickGui(sculptButtonCenter(2));
        builder.dragWorld(
            world(start) + IRMath::vec3(0, 0, -0.5f),
            world(end) + IRMath::vec3(0, 0, -0.5f)
        );
        builder.expectVoxelColor({7, 5, start.z}, 4, "paint_changes_existing_color");
        builder.expectPartAuthoredCount(0, 9, "paint_adds_no_geometry");

        builder.segment("cancel");
        builder.clickGui(sculptButtonCenter(1));
        builder.dragWorld(
            world(start) + IRMath::vec3(0, 0, -0.5f),
            world(end) + IRMath::vec3(0, 0, -0.5f)
        );
        builder.expectPartAuthoredCount(0, 9, "escape_restores_live_stroke");
        builder.expectVoxelColor({7, 5, start.z}, 4, "escape_restores_color");

        builder.segment("save");
        builder.save();
        builder.segment("clear");
        builder.clearEntityScene();
        builder.expectPartCount(0, "clear_before_reload");
        builder.segment("reload");
        builder.reload();
        builder.expectPartAuthoredCount(0, 9, "stroke_survives_reload");
        builder.expectVoxelColor({7, 5, start.z}, 4, "paint_survives_reload");
        // Toggle class painting while the brush is still held, then release.
        // A following gesture must get its own history entry, not resume the
        // interrupted stroke and interpolate across the gap between rows.
        const IRMath::ivec3 interruptedStart{3, 8, start.z};
        const IRMath::ivec3 interruptedEnd{11, 8, start.z};
        const IRMath::ivec3 nextStart{3, 10, start.z};
        const IRMath::ivec3 nextEnd{11, 10, start.z};
        builder.segment("mode_interrupt");
        builder.clickGui(sculptButtonCenter(0));
        builder.dragWorld(floorWorld(interruptedStart), floorWorld(interruptedEnd));
        builder.expectPartAuthoredCount(0, 18, "mode_change_preserves_completed_brush_cells");
        builder.segment("after_mode_interrupt");
        builder.tapKey(IRInput::kKeyButtonU);
        builder.dragWorld(floorWorld(nextStart), floorWorld(nextEnd));
        builder.expectPartAuthoredCount(0, 27, "next_stroke_does_not_resume_interrupted_path");
        builder.segment("undo_after_mode_interrupt");
        builder.chordKey(IRInput::kKeyButtonLeftControl, IRInput::kKeyButtonZ);
        builder.expectPartAuthoredCount(0, 18, "undo_removes_only_following_stroke");
        builder.expectOccupancy({7, 8, start.z}, true, "interrupted_stroke_has_its_own_history");
        builder.expectOccupancy({7, 10, start.z}, false, "following_stroke_undone");
        builder.segment("undo_interrupted_stroke");
        builder.chordKey(IRInput::kKeyButtonLeftControl, IRInput::kKeyButtonZ);
        builder.expectPartAuthoredCount(0, 9, "second_undo_removes_interrupted_stroke");

        for (int workspace = 0; workspace < 5; ++workspace) {
            builder.segment(("workspace_" + std::to_string(workspace)).c_str());
            builder.clickGui(workspaceTabAim(workspace));
        }
        builder.segment("workspace_return_sculpt");
        builder.clickGui(workspaceTabAim(0));
        Recipe recipe = builder.finish();
        static constexpr int workspaceChecks[] = {0, 1, 2, 3, 4};
        for (Segment &segment : recipe.segments_) {
            for (int workspace = 0; workspace < 5; ++workspace) {
                if (segment.label_.ends_with("workspace_" + std::to_string(workspace)))
                    segment.assertions_.push_back(
                        IRPrefab::GuiTest::predicate(
                            &evaluateWorkspaceCheck,
                            &workspaceChecks[workspace],
                            "workspace_visibility"
                        )
                    );
            }
            if (segment.label_.ends_with("workspace_4"))
                segment.assertions_.push_back(
                    IRPrefab::GuiTest::predicate(
                        &evaluatePanelTitlesNative,
                        nullptr,
                        "panel_titles_draw_bold_16px"
                    )
                );
            if (segment.label_.ends_with("hover_floor")) {
                IRVideo::GuiInputEvent move{};
                move.type_ = IRVideo::GuiInputEvent::Type::MOVE;
                segment.events_.push_back(move);
                segment.aims_.push_back({0, floorWorld(start)});
            }
            if (segment.label_ == recipe.name_ + "_mode_interrupt") {
                // Replace the brush release with U-down, U-up, then mouse-up.
                auto &release = segment.events_.back();
                const int frame = release.frameOffset_;
                release.type_ = IRVideo::GuiInputEvent::Type::PRESS;
                release.button_ = IRInput::kKeyButtonU;
                IRVideo::GuiInputEvent keyUp{};
                keyUp.frameOffset_ = frame + 1;
                keyUp.type_ = IRVideo::GuiInputEvent::Type::RELEASE;
                keyUp.button_ = IRInput::kKeyButtonU;
                segment.events_.push_back(keyUp);
                keyUp.frameOffset_ = frame + 2;
                keyUp.button_ = IRInput::kMouseButtonLeft;
                segment.events_.push_back(keyUp);
            }
            if (segment.label_.ends_with("cancel")) {
                auto &release = segment.events_.back();
                const int frame = release.frameOffset_;
                release.type_ = IRVideo::GuiInputEvent::Type::PRESS;
                release.button_ = IRInput::kKeyButtonEscape;
                IRVideo::GuiInputEvent keyUp{};
                keyUp.frameOffset_ = frame + 1;
                keyUp.type_ = IRVideo::GuiInputEvent::Type::RELEASE;
                keyUp.button_ = IRInput::kKeyButtonEscape;
                segment.events_.push_back(keyUp);
                keyUp.frameOffset_ = frame + 2;
                keyUp.button_ = IRInput::kMouseButtonLeft;
                segment.events_.push_back(keyUp);
            }
        }
        return recipe;
    }

    case Id::MODULE:
        break;
    case Id::DRAG_PROBE:
        return detail::buildDragProbe(sceneSize, sceneOrigin);
    case Id::PLACE_BELOW:
        return detail::buildPlaceBelow(sceneSize, sceneOrigin);
    case Id::FILL_GHOST:
        return detail::buildFillGhost(sceneSize, sceneOrigin);
    case Id::FACE_PICK:
        return detail::buildFacePick(sceneSize, sceneOrigin);
    case Id::ROCK:
        return detail::buildRock(sceneSize, sceneOrigin);
    case Id::MUSHROOM:
        return detail::buildMushroom(sceneSize, sceneOrigin);
    case Id::ANT:
        return detail::buildAnt(sceneSize, sceneOrigin);
    case Id::BIRD:
        return detail::buildBird(sceneSize, sceneOrigin);
    case Id::TREE:
        return detail::buildTree(sceneSize, sceneOrigin);
    case Id::PARTS_ROUNDTRIP: {
        Builder builder("parts_roundtrip", sceneSize, sceneOrigin, nullptr, true);
        const IRMath::ivec3 center(sceneSize.x / 2, sceneSize.y / 2, sceneSize.z / 2);
        const IRMath::ivec3 blobFront = center + IRMath::ivec3(0, 0, -2);
        const IRMath::ivec3 first = center + IRMath::ivec3(0, 0, -3);
        const IRMath::ivec3 second = center + IRMath::ivec3(-1, 0, -3);
        const IRMath::ivec3 prime(center.x, center.y, sceneSize.z - 2);

        builder.segment("prime_single_set_undo");
        builder.click(prime);

        builder.segment("enter_entity_scene");
        builder.addVoxelPart();
        builder.expectPartOccupancy(0, prime, true, "existing_asset_preserved");
        builder.segment("undo_new_part_preserves_original");
        builder.chordKey(IRInput::kKeyButtonLeftControl, IRInput::kKeyButtonZ);
        builder.expectPartCount(1, "only_appended_part_undone");
        builder.expectPartOccupancy(0, prime, true, "original_survives_new_part_undo");
        builder.segment("redo_new_part");
        builder.chordKey(IRInput::kKeyButtonLeftControl, IRInput::kKeyButtonY);
        builder.addVoxelPart();
        builder.expectPartAuthoredCount(1, 0, "first_part_starts_clear");
        builder.expectPartAuthoredCount(2, 0, "second_part_starts_clear");

        // The gizmo is dragged while the part is still clear.
        const IRMath::vec3 pivot = detail::partPivot(sceneSize, sceneOrigin);
        const IRMath::vec3 movedPivot = pivot + detail::kGizmoDragPartDelta;
        builder.segment("move_second");
        builder.toggleTransformMode();
        builder.dragPartGizmo(
            pivot + detail::kGizmoDragGrabOffset,
            pivot + detail::kGizmoDragGrabOffset + detail::kGizmoDragPull,
            detail::kGizmoDragPartDelta
        );
        builder.toggleTransformMode();
        builder.expectPartTransform(2, movedPivot, 0.25f, true, "second_part_moved_by_gizmo");
        builder.expectPartTransform(1, pivot, 0.25f, true, "first_part_stays_at_its_pivot");

        builder.segment("bake_second");
        builder.bakeSphere(detail::kFirstWriteBlobRadius);
        builder.expectPartOccupancy(2, blobFront, true, "second_part_blob_baked");
        builder.expectPartOccupancy(2, first, false, "second_part_paint_cell_empty");

        builder.segment("paint_second");
        builder.click(second);
        builder.expectPartOccupancy(2, second, true, "second_part_cell_painted");

        builder.segment("bake_first");
        builder.nextPart();
        builder.nextPart();
        builder.bakeSphere(detail::kFirstWriteBlobRadius);
        builder.expectPartOccupancy(1, blobFront, true, "first_part_blob_baked");

        builder.segment("paint_first");
        builder.click(first);
        builder.expectPartOccupancy(1, first, true, "first_part_cell_painted");

        builder.segment("save");
        builder.save();
        builder.segment("clear");
        builder.clearEntityScene();
        builder.chordKey(IRInput::kKeyButtonLeftControl, IRInput::kKeyButtonZ);
        builder.segment("load");
        builder.reload();
        builder.expectPartOccupancy(0, prime, true, "original_asset_survives_reload");
        builder.expectPartOccupancy(1, first, true, "first_part_survives_reload");
        builder.expectPartOccupancy(2, second, true, "second_part_survives_reload");
        builder
            .expectPartTransform(2, pivot, 0.25f, false, "pre_move_transform_fails_after_reload");
        builder.expectPartTransform(1, pivot, 0.25f, true, "unmoved_transform_survives_reload");
        builder.expectPartTransform(2, movedPivot, 0.25f, true, "moved_transform_survives_reload");
        builder.expectPartAnchor(
            2,
            IRComponents::EntityAnchor::CENTER,
            "center_anchor_survives_reload"
        );
        return builder.finish();
    }
    case Id::REMOVE_PART: {
        Builder builder("remove_part", sceneSize, sceneOrigin, moduleView);
        for (const std::string &error : componentSpec.errors_)
            builder.recordError(error);
        if (!componentSpec.errors_.empty())
            return builder.finish();
        const IRMath::ivec3 center(sceneSize.x / 2, sceneSize.y / 2, sceneSize.z / 2);
        const IRMath::ivec3 edited = center + IRMath::ivec3(0, 0, -3);
        const IRMath::ivec3 blobFront = center + IRMath::ivec3(0, 0, -2);
        const IRMath::ivec3 groupEdit = edited;
        // The moved source sits beneath the module panels with the default
        // camera. Pan its world gestures so their deferred aims reach the scene.
        const IRMath::vec2 editCameraIso(16.0f, 0.0f);
        const IRMath::vec3 groupAxis(0.0f, 0.0f, 1.0f);
        const IRMath::ivec3 groupPartA = rotateCell(groupEdit, sceneSize, groupAxis, -2, 3);
        const IRMath::ivec3 groupPartB = rotateCell(groupEdit, sceneSize, groupAxis, -1, 3);

        builder.segment("cold_undo_edit");
        builder.addVoxelPart();
        builder.bakeSphere(detail::kFirstWriteBlobRadius);

        builder.segment("cold_undo_paint");
        builder.click(edited);
        builder.expectPartOccupancy(0, edited, true, "edit_exists_before_removal");

        builder.segment("remove_source");
        builder.removeSelectedPart();
        builder.expectPartCount(0, "part_removed");

        builder.segment("source_setup");
        builder.discardRemovedPart();
        builder.addVoxelPart();
        builder.addVoxelPart();
        builder.dragLodSlider(SliderTarget::LOD_FINE, 2);

        // The gizmo is dragged while the source is still clear.
        const IRMath::vec3 pivot = detail::partPivot(sceneSize, sceneOrigin);
        const IRMath::vec3 movedPivot = pivot + detail::kGizmoDragPartDelta;
        builder.segment("move_source", kSessionZoom, editCameraIso);
        builder.toggleTransformMode();
        builder.dragPartGizmo(
            pivot + detail::kGizmoDragGrabOffset,
            pivot + detail::kGizmoDragGrabOffset + detail::kGizmoDragPull,
            detail::kGizmoDragPartDelta
        );
        builder.toggleTransformMode();
        builder.expectPartTransform(1, movedPivot, 0.25f, true, "source_moved_by_gizmo");

        builder.segment("bake_source");
        builder.bakeSphere(detail::kFirstWriteBlobRadius);

        builder.segment("attach_source_component");
        builder.attachComponent(componentSpec.component_);
        builder.setComponentField(
            componentSpec.component_,
            componentSpec.field_,
            componentSpec.typedText_
        );
        builder.expectComponentValue(
            1,
            componentSpec.component_,
            componentSpec.field_,
            componentSpec.value_,
            true,
            "source_component_has_distinct_value"
        );

        builder.segment("array_and_edit_source", kSessionZoom, editCameraIso);
        builder.applyRadialArray(3);
        builder.nextPart();
        builder.nextPart();
        builder.click(edited);
        builder.expectPartOccupancy(1, edited, true, "source_edit_before_removal");

        builder.segment("preview_source");
        builder.chordKey(IRInput::kKeyButtonLeftControl, IRInput::kKeyButtonM);
        builder.expectCanvasCount(1, "preview_owns_private_canvas");

        builder.segment("remove_source_with_preview");
        builder.removeSelectedPart();
        builder.expectPartCount(4, "source_removal_drops_part_count");
        builder.expectSelectedPartVisible(1, "source_removal_selects_neighbor");
        builder.expectCanvasCount(0, "source_removal_releases_preview_canvas");

        builder.segment("undo_previewed_source_removal");
        builder.undoRemovedPart();
        builder.expectPartCount(5, "undo_restores_source_count");
        builder.expectSelectedPartVisible(1, "undo_reselects_restored_source");

        builder.segment("detached_source");
        builder.tapKey(IRInput::kKeyButtonM);
        builder.expectCanvasCount(1, "detached_source_owns_private_canvas");
        builder.expectRotationMode(
            1,
            IRComponents::RotationMode::DETACHED,
            "source_uses_non_default_mode_and_canvas"
        );

        builder.segment("remove_detached_source");
        builder.removeSelectedPart();
        builder.expectPartCount(4, "detached_source_removal_drops_part_count");
        builder.expectCanvasCount(0, "detached_source_removal_releases_canvas");

        builder.segment("undo_detached_source_removal");
        builder.undoRemovedPart();
        builder.expectPartCount(5, "undo_restores_detached_source_count");
        builder.expectSelectedPartVisible(1, "undo_reselects_detached_source");
        builder.expectPartId(1, "part_2", "undo_restores_authored_part_id");
        builder.expectPartTransform(1, movedPivot, 0.25f, true, "undo_restores_transform");
        builder.expectSliderValue(SliderTarget::LOD_FINE, 2.0f, 0.01f, "undo_restores_lod_band");
        builder.expectPartOccupancy(1, edited, true, "undo_restores_voxels");
        builder.expectRotationMode(
            1,
            IRComponents::RotationMode::DETACHED,
            "undo_restores_non_default_mode_and_canvas"
        );
        builder.expectCanvasCount(1, "undo_restores_source_private_canvas");
        builder.expectComponentValue(
            1,
            componentSpec.component_,
            componentSpec.field_,
            componentSpec.value_,
            true,
            "undo_restores_component_value"
        );

        builder.segment("undo_pre_removal_edit");
        builder.chordKey(IRInput::kKeyButtonLeftControl, IRInput::kKeyButtonZ);
        builder.expectPartOccupancy(1, edited, false, "older_edit_targets_restored_entity");

        builder.segment("select_rotation_group_member");
        builder.nextPart();
        builder.nextPart();
        builder.nextPart();
        builder.toggleRotationalSymmetry();
        builder.expectSelectedPartVisible(4, "rotation_group_member_selected");

        builder.segment("remove_rotation_group_member");
        builder.removeSelectedPart();
        builder.expectPartCount(4, "rotation_group_shrinks_by_one");
        builder.expectSelectedPartVisible(3, "short_group_selects_surviving_neighbor");

        builder.segment("short_group_edit", kSessionZoom, editCameraIso);
        builder.click(groupEdit);
        builder.expectPartOccupancy(3, groupEdit, true, "short_group_edits_selected_survivor");
        builder.expectPartOccupancy(2, groupPartA, false, "short_group_does_not_fan_out");

        builder.segment("undo_short_group_edit");
        builder.chordKey(IRInput::kKeyButtonLeftControl, IRInput::kKeyButtonZ);
        builder.expectPartOccupancy(3, groupEdit, false, "short_group_edit_undoes_first");

        builder.segment("restore_rotation_group_member");
        builder.undoRemovedPart();
        builder.expectPartCount(5, "rotation_group_member_restored");
        builder.expectSelectedPartVisible(4, "restored_group_member_reselected");

        builder.segment("restored_group_edit", kSessionZoom, editCameraIso);
        builder.click(groupEdit);
        builder
            .expectPartOccupancy(2, groupPartA, true, "restored_group_first_member_receives_edit");
        builder
            .expectPartOccupancy(3, groupPartB, true, "restored_group_second_member_receives_edit");
        builder.expectPartOccupancy(
            4,
            groupEdit,
            true,
            "restored_group_selected_member_receives_edit"
        );

        builder.segment("save_without_source");
        builder.nextPart();
        builder.nextPart();
        builder.removeSelectedPartWithButton();
        builder.save();
        builder.expectManifestOmits("id = \"part_2\"", "removed_source_omitted_from_manifest");
        builder.expectManifestContains("id = \"part_3\"", "surviving_group_id_in_manifest");

        builder.segment("reload_survivors");
        builder.reload();
        builder.expectPartCount(4, "reload_keeps_only_surviving_parts");
        builder.expectPartOccupancy(1, blobFront, true, "surviving_group_state_survives_reload");
        return builder.finish();
    }
    case Id::ANIMATION_BOUNDARY: {
        Builder builder("animation_boundary", sceneSize, sceneOrigin, moduleView, true);
        builder.segment("bare_a_is_navigation");
        builder.tapKey(IRInput::kKeyButtonA);
        builder.segment("bare_d_is_navigation");
        builder.tapKey(IRInput::kKeyButtonD);
        builder.segment("shift_a_adds_frame");
        builder.chordKey(IRInput::kKeyButtonLeftShift, IRInput::kKeyButtonA);
        builder.segment("shift_d_duplicates_frame");
        builder.chordKey(IRInput::kKeyButtonLeftShift, IRInput::kKeyButtonD);
        builder.segment("add_button");
        builder.clickGui(IRMath::vec2(kAddFrameButtonPos + kFrameButtonSize / 2));
        builder.segment("duplicate_button");
        builder.clickGui(IRMath::vec2(kDuplicateFrameButtonPos + kFrameButtonSize / 2));
        builder.segment("start_playback");
        builder.tapKey(IRInput::kKeyButtonP);
        builder.segment("animated_conversion_refused");
        builder.chordKey(IRInput::kKeyButtonLeftControl, IRInput::kKeyButtonP);
        builder.segment("reduce_to_single_frame");
        builder.tapKey(IRInput::kKeyButtonP);
        for (int i = 0; i < 4; ++i)
            builder.tapKey(IRInput::kKeyButtonBackspace);
        builder.segment("enter_entity_stops_playback");
        builder.addVoxelPart();
        builder.bakeSphere(detail::kFirstWriteBlobRadius);
        const IRMath::ivec3 center(sceneSize.x / 2, sceneSize.y / 2, sceneSize.z / 2);
        builder.expectPartOccupancy(1, center, true, "first_part_created");
        builder.segment("second_part");
        builder.setPartSize(IRMath::ivec3(5, 5, 5));
        builder.addVoxelPart();
        builder.segment("refuse_frame_commands_and_buttons");
        builder.chordKey(IRInput::kKeyButtonLeftShift, IRInput::kKeyButtonA);
        builder.chordKey(IRInput::kKeyButtonLeftShift, IRInput::kKeyButtonD);
        builder.tapKey(IRInput::kKeyButtonBackspace);
        builder.tapKey(IRInput::kKeyButtonLeft);
        builder.tapKey(IRInput::kKeyButtonRight);
        builder.tapKey(IRInput::kKeyButtonP);
        builder.tapKey(IRInput::kKeyButtonL);
        builder.clickGui(IRMath::vec2(kAddFrameButtonPos + kFrameButtonSize / 2));
        builder.clickGui(IRMath::vec2(kDuplicateFrameButtonPos + kFrameButtonSize / 2));
        builder.expectPartAuthoredCount(2, 0, "empty_second_part_stays_empty");
        builder.expectPartOccupancy(1, center, true, "first_part_keeps_geometry");
        builder.segment("save");
        builder.save();
        builder.segment("reload");
        builder.reload();
        builder.expectPartCount(3, "original_and_both_parts_reload");
        builder.expectPartAuthoredCount(2, 0, "empty_part_reloads_empty");
        builder.expectPartOccupancy(1, center, true, "first_part_reloads_intact");
        Recipe recipe = builder.finish();
        static constexpr AnimationBoundaryCheck checks[] = {
            {1, 0, false, false, false},
            {1, 0, false, false, false},
            {2, 1, false, false, true},
            {3, 2, false, false, true},
            {4, 3, false, false, true},
            {5, 4, false, false, true},
            {5, -1, true, false, true},
            {5, -1, true, false, true},
            {1, 0, false, false, true},
            {1, 0, false, true, true},
            {1, 0, false, true, true},
            {1, 0, false, true, true},
            {1, 0, false, true, true},
            {1, 0, false, true, true},
        };
        for (std::size_t i = 0; i < std::size(checks); ++i) {
            recipe.segments_[i].assertions_.push_back(
                IRPrefab::GuiTest::predicate(
                    &evaluateAnimationBoundaryCheck,
                    &checks[i],
                    "animation_document_boundary"
                )
            );
        }
        return recipe;
    }
    case Id::UNDO_HISTORY: {
        Builder builder("undo_history", sceneSize, sceneOrigin, moduleView, true);
        const IRMath::ivec3 center(sceneSize.x / 2, sceneSize.y / 2, sceneSize.z / 2);
        const IRMath::ivec3 edited = center + IRMath::ivec3(0, 0, -3);
        const IRMath::ivec3 singleAssetEdit(center.x, center.y, sceneSize.z - 2);

        builder.segment("single_asset_stroke");
        builder.click(singleAssetEdit);
        builder.expectOccupancy(singleAssetEdit, true, "single_asset_stroke_exists");

        builder.segment("single_asset_other_frame");
        builder.duplicateFrame();
        builder.chordKey(IRInput::kKeyButtonLeftControl, IRInput::kKeyButtonZ);
        builder.expectOccupancy(singleAssetEdit, true, "duplicate_has_separate_history");

        builder.segment("single_asset_source_undo");
        builder.prevFrame();
        builder.chordKey(IRInput::kKeyButtonLeftControl, IRInput::kKeyButtonZ);
        builder.expectOccupancy(singleAssetEdit, false, "source_frame_keeps_its_history");

        builder.segment("setup");
        builder.tapKey(IRInput::kKeyButtonBackspace);
        builder.addVoxelPart();
        // Explicitly start a fresh composite after proving single-asset history.
        builder.clearEntityScene();
        builder.discardRemovedPart();
        builder.addVoxelPart();
        builder.bakeSphere(detail::kFirstWriteBlobRadius);

        builder.segment("stroke");
        builder.click(edited);
        builder.expectPartOccupancy(0, edited, true, "stroke_changes_cell");

        builder.segment("part_frame_commands_refused");
        builder.chordKey(IRInput::kKeyButtonLeftShift, IRInput::kKeyButtonD);
        builder.tapKey(IRInput::kKeyButtonLeft);
        builder.expectPartOccupancy(0, edited, true, "frame_commands_preserve_part");

        builder.segment("source_undo");
        builder.chordKey(IRInput::kKeyButtonLeftControl, IRInput::kKeyButtonZ);
        builder.expectPartOccupancy(0, edited, false, "stroke_undo_restores_cell");

        builder.segment("source_redo");
        builder.chordKey(IRInput::kKeyButtonLeftControl, IRInput::kKeyButtonY);
        builder.expectPartOccupancy(0, edited, true, "stroke_redo_restores_final_cell");

        builder.segment("remove_part");
        builder.removeSelectedPart();
        builder.expectPartCount(0, "part_removed");

        builder.segment("restore_part");
        builder.undoRemovedPart();
        builder.expectPartCount(1, "part_restored");
        builder.expectPartOccupancy(0, edited, true, "restored_part_keeps_authored_payload");

        builder.segment("reremove_part");
        builder.chordKey(IRInput::kKeyButtonLeftControl, IRInput::kKeyButtonY);
        builder.expectPartCount(0, "part_redo_removes_again");

        builder.segment("create_remove_replay_setup");
        builder.addVoxelPart();
        builder.applyRadialArray(2);
        builder.removeSelectedPart();
        builder.expectPartCount(2, "array_copy_removed");

        builder.segment("create_remove_replay_restore");
        builder.undoRemovedPart();
        builder.expectPartCount(3, "array_copy_restored");

        builder.segment("create_remove_replay_undo_create");
        builder.chordKey(IRInput::kKeyButtonLeftControl, IRInput::kKeyButtonZ);
        builder.expectPartCount(1, "restored_copy_removed_with_creation");

        builder.segment("create_remove_replay_redo_create");
        builder.chordKey(IRInput::kKeyButtonLeftControl, IRInput::kKeyButtonY);
        builder.expectPartCount(3, "array_copies_restored_without_duplicates");

        builder.segment("create_remove_replay_redo_remove");
        builder.chordKey(IRInput::kKeyButtonLeftControl, IRInput::kKeyButtonY);
        builder.expectPartCount(2, "restored_copy_removed_again");
        return builder.finish();
    }
    case Id::TIER_SCRUB: {
        Builder builder("tier_scrub", sceneSize, sceneOrigin);
        constexpr int kPartA = 0;
        constexpr int kPartB = 1;
        constexpr int kFollowsZoom = -1;
        constexpr float kTolerance = 0.01f;

        builder.segment("enter_entity_scene");
        builder.addVoxelPart();
        builder.addVoxelPart();
        builder.expectPartGated(kPartB, false, kFollowsZoom, "default_band_drawn_at_zoom_tier");

        builder.segment("band_b");
        builder.dragLodSlider(SliderTarget::LOD_FINE, 3);
        builder.expectSliderValue(SliderTarget::LOD_FINE, 3.0f, kTolerance, "b_fine_dragged");
        builder.expectSliderValue(SliderTarget::LOD_COARSE, 4.0f, kTolerance, "b_coarse_kept");

        builder.segment("band_a");
        builder.nextPart();
        builder.dragLodSlider(SliderTarget::LOD_COARSE, 1);
        builder.expectSliderValue(SliderTarget::LOD_FINE, 0.0f, kTolerance, "a_fine_kept");
        builder.expectSliderValue(SliderTarget::LOD_COARSE, 1.0f, kTolerance, "a_coarse_dragged");
        builder.expectPartGated(kPartA, true, kFollowsZoom, "a_gated_out_at_zoom_tier");
        builder.expectPartGated(kPartB, true, kFollowsZoom, "b_gated_out_at_zoom_tier");

        builder.segment("scrub_tier0");
        builder.dragLodSlider(SliderTarget::LOD_TIER, 0);
        builder.expectPartGated(kPartA, false, 0, "a_drawn_at_tier0");
        builder.expectPartGated(kPartB, true, 0, "b_gated_at_tier0");

        builder.segment("scrub_tier4");
        builder.dragLodSlider(SliderTarget::LOD_TIER, 4);
        builder.expectPartGated(kPartA, true, 4, "a_gated_at_tier4");
        builder.expectPartGated(kPartB, false, 4, "b_drawn_at_tier4");

        builder.segment("follow_zoom");
        builder.toggleLodFollowZoom();
        builder.expectPartGated(kPartA, true, kFollowsZoom, "a_follows_zoom_tier");
        builder.expectPartGated(kPartB, true, kFollowsZoom, "b_follows_zoom_tier");

        builder.segment("hotkey_coarser");
        builder.tapKey(IRInput::kKeyButtonPeriod);
        builder.expectSliderValue(SliderTarget::LOD_TIER, 3.0f, kTolerance, "tier_stepped_coarser");
        builder.expectPartGated(kPartA, true, 3, "a_gated_at_tier3");
        builder.expectPartGated(kPartB, false, 3, "b_drawn_at_tier3");

        builder.segment("hotkey_finer");
        builder.tapKey(IRInput::kKeyButtonComma);
        builder.tapKey(IRInput::kKeyButtonComma);
        builder.expectPartGated(kPartA, false, 1, "a_drawn_at_tier1");
        builder.expectPartGated(kPartB, true, 1, "b_gated_at_tier1");

        builder.segment("follow_zoom_again");
        builder.toggleLodFollowZoom();
        builder.expectPartGated(kPartA, true, kFollowsZoom, "a_released_to_zoom_tier");

        builder.segment("save");
        builder.save();
        builder.expectManifestContains("lod = { fine = 0, coarse = 1 }", "a_band_saved");
        builder.expectManifestContains("lod = { fine = 3, coarse = 4 }", "b_band_saved");

        builder.segment("clear");
        builder.clearEntityScene();

        builder.segment("load");
        builder.reload();
        builder.expectSliderValue(SliderTarget::LOD_FINE, 0.0f, kTolerance, "a_fine_reloaded");
        builder.expectSliderValue(SliderTarget::LOD_COARSE, 1.0f, kTolerance, "a_coarse_reloaded");
        builder.expectPartGated(kPartA, true, kFollowsZoom, "a_band_gates_after_reload");
        builder.expectPartGated(kPartB, true, kFollowsZoom, "b_band_gates_after_reload");

        builder.segment("reload_b");
        builder.nextPart();
        builder.expectSliderValue(SliderTarget::LOD_FINE, 3.0f, kTolerance, "b_fine_reloaded");
        builder.expectSliderValue(SliderTarget::LOD_COARSE, 4.0f, kTolerance, "b_coarse_reloaded");
        return builder.finish();
    }
    case Id::RADIAL_ARRAY: {
        Builder builder("radial_array", sceneSize, sceneOrigin);
        builder.segment("source_lod");
        builder.addVoxelPart();
        builder.dragLodSlider(SliderTarget::LOD_FINE, 3);
        builder.dragLodSlider(SliderTarget::LOD_TIER, 0);

        builder.segment("array");
        builder.applyRadialArray(6);
        builder.expectPartCount(7, "six_copies_plus_source");
        builder.expectPartGated(1, true, 0, "copy_keeps_band_and_tier_pin");
        const IRMath::vec3 pivot = detail::partPivot(sceneSize, sceneOrigin);
        for (int i = 0; i < 6; ++i) {
            const float angle = IRMath::kTwoPi * static_cast<float>(i) / 6.0f;
            builder.expectPartTransform(
                i + 1,
                pivot + IRMath::vec3(4.0f * IRMath::cos(angle), 4.0f * IRMath::sin(angle), 0.0f),
                1.0f,
                true,
                "radial_copy_transform_" + std::to_string(i)
            );
        }
        builder.segment("save");
        builder.save();
        builder.segment("undo");
        builder.chordKey(IRInput::kKeyButtonLeftControl, IRInput::kKeyButtonZ);
        builder.expectPartCount(1, "array_undo_restores_source_only");
        return builder.finish();
    }
    case Id::LINEAR_ARRAY: {
        Builder builder("linear_array", sceneSize, sceneOrigin);
        builder.segment("source");
        builder.addVoxelPart();

        builder.segment("array");
        builder.chordKey(IRInput::kKeyButtonLeftControl, IRInput::kKeyButtonL);
        builder.expectPartCount(4, "three_copies_plus_source");
        const IRMath::vec3 pivot = detail::partPivot(sceneSize, sceneOrigin);
        builder.expectPartTransform(0, pivot, 1.0f, true, "linear_source_at_its_pivot");
        for (int i = 0; i < 3; ++i) {
            builder.expectPartTransform(
                i + 1,
                pivot + IRMath::vec3(static_cast<float>(i + 1) * 2.0f, 0.0f, 0.0f),
                1.0f,
                true,
                "linear_copy_transform_" + std::to_string(i)
            );
            builder.expectPartTransform(
                i + 1,
                pivot,
                1.0f,
                false,
                "linear_copy_not_at_source_" + std::to_string(i)
            );
        }
        return builder.finish();
    }
    case Id::NWAY_SYMMETRY: {
        Builder builder("nway_symmetry", sceneSize, sceneOrigin);
        // The array copies the source's baked blob into every copy, so the
        // stroke has a face to pick on the selected copy. The three rotated
        // paint cells are distinct cells in front of that blob.
        const IRMath::ivec3 center(sceneSize.x / 2, sceneSize.y / 2, sceneSize.z / 2);
        const IRMath::ivec3 blobFront = center + IRMath::ivec3(0, 0, -2);
        const IRMath::ivec3 source = center + IRMath::ivec3(0, 0, -3);
        const IRMath::vec3 axis(0.0f, 0.0f, 1.0f);
        const IRMath::ivec3 onPart1 = rotateCell(source, sceneSize, axis, -2, 3);
        const IRMath::ivec3 onPart2 = rotateCell(source, sceneSize, axis, -1, 3);

        builder.segment("bake_source");
        builder.addVoxelPart();
        builder.bakeSphere(detail::kFirstWriteBlobRadius);

        builder.segment("array");
        builder.applyRadialArray(3);
        builder.toggleRotationalSymmetry();
        builder.expectPartCount(4, "three_copy_rotation_group");
        builder.expectPartOccupancy(3, blobFront, true, "copy_carries_baked_blob");

        builder.segment("arm");
        builder.expectPartOccupancy(1, onPart1, false, "first_sibling_empty_before_stroke");
        builder.expectPartOccupancy(2, onPart2, false, "second_sibling_empty_before_stroke");
        builder.expectPartOccupancy(3, source, false, "source_empty_before_stroke");

        builder.segment("paint");
        builder.click(source);
        builder.expectPartOccupancy(1, onPart1, true, "first_sibling_receives_stroke");
        builder.expectPartOccupancy(2, onPart2, true, "second_sibling_receives_stroke");
        builder.expectPartOccupancy(3, source, true, "source_receives_stroke");
        return builder.finish();
    }
    case Id::MODE_PREVIEW: {
        constexpr IRMath::ivec3 kPreviewSize{6, 6, 6};
        const IRMath::vec3 previewOrigin =
            IRComponents::anchorOffset(IRComponents::EntityAnchor::CENTER, kPreviewSize);
        Builder builder("mode_preview", kPreviewSize, previewOrigin);
        builder.segment("grid");
        builder.expectCanvasCount(0, "grid_has_no_private_canvas");
        builder.expectRotationMode(0, IRComponents::RotationMode::GRID, "part_starts_grid");

        builder.segment("rotated_pick");
        builder.toggleEraseMode();
        builder.clickExpectingNoEdit(IRMath::ivec3(0, 3, 5));
        builder.expectPartAuthoredCount(0, 192, "rotated_part_keeps_authored_occupancy");
        builder.expectPartEditable(0, false, "rotated_part_rejected_by_edit_pick");
        builder.toggleEraseMode();

        builder.segment("detached");
        builder.tapKey(IRInput::kKeyButtonM);
        builder.expectCanvasCount(1, "detached_allocates_private_canvas");
        builder
            .expectRotationMode(0, IRComponents::RotationMode::DETACHED, "part_cycles_to_detached");

        builder.segment("detached_array");
        builder.applyRadialArrayToLiveScene(2);
        builder.expectPartCount(3, "detached_array_copies_created");
        builder.expectCanvasCount(3, "detached_array_copies_allocate_canvases");
        builder.expectRotationMode(
            2,
            IRComponents::RotationMode::DETACHED,
            "detached_array_copy_reconciles_canvas"
        );

        builder.segment("detached_array_undo");
        builder.chordKey(IRInput::kKeyButtonLeftControl, IRInput::kKeyButtonZ);
        builder.expectPartCount(1, "detached_array_undo_restores_source");
        builder.expectCanvasCount(1, "detached_array_undo_releases_copy_canvases");

        builder.segment("grid_return");
        builder.tapKey(IRInput::kKeyButtonM);
        builder.tapKey(IRInput::kKeyButtonM);
        builder.expectCanvasCount(0, "grid_releases_private_canvas");
        builder.expectRotationMode(0, IRComponents::RotationMode::GRID, "part_cycles_back_to_grid");

        builder.segment("preview_twin");
        builder.dragLodSlider(SliderTarget::LOD_FINE, 3);
        builder.dragLodSlider(SliderTarget::LOD_TIER, 0);
        builder.chordKey(IRInput::kKeyButtonLeftControl, IRInput::kKeyButtonM);
        builder.expectCanvasCount(1, "preview_twin_owns_private_canvas");
        builder.expectPartGated(0, true, 0, "preview_source_respects_band_and_tier_pin");
        builder.expectPreviewGated(true, 0, "preview_twin_copies_band_and_tier_pin");
        builder.expectRotationMode(
            0,
            IRComponents::RotationMode::GRID,
            "preview_does_not_change_authored_mode"
        );

        builder.segment("preview_off");
        builder.chordKey(IRInput::kKeyButtonLeftControl, IRInput::kKeyButtonM);
        builder.expectCanvasCount(0, "preview_toggle_releases_twin_canvas");

        builder.segment("preview_recreated");
        builder.chordKey(IRInput::kKeyButtonLeftControl, IRInput::kKeyButtonM);
        builder.expectCanvasCount(1, "preview_recreated_before_selection_change");

        builder.segment("preview_selection_change");
        builder.addVoxelPart();
        builder.expectPartCount(2, "new_part_changes_selection");
        builder.expectCanvasCount(0, "selection_change_releases_preview_canvas");
        return builder.finish();
    }
    case Id::MODE_PREVIEW_SHOTS: {
        Builder builder("mode_preview", sceneSize, sceneOrigin);
        builder.segment("grid");
        builder.expectRotationMode(0, IRComponents::RotationMode::GRID, "shot_starts_grid");
        builder.segment("revox");
        builder.tapKey(IRInput::kKeyButtonM);
        builder.tapKey(IRInput::kKeyButtonM);
        builder.expectCanvasCount(1, "revox_owns_private_canvas");
        builder.expectRotationMode(
            0,
            IRComponents::RotationMode::DETACHED_REVOXELIZE,
            "shot_cycles_to_revox"
        );
        return builder.finish();
    }
    case Id::ACTIONS_WORKFLOW:
        return buildActionsWorkflow(sceneSize, sceneOrigin);
    case Id::ACTIONS_RESTART:
        return buildActionsRestart(sceneSize, sceneOrigin);
    case Id::TEXT_INPUT_COMMAND_CAPTURE: {
        Builder builder("text_input_command_capture", sceneSize, sceneOrigin);

        builder.segment("enter_entity_scene");
        builder.addVoxelPart();
        builder.addVoxelPart();

        int selectedPart = 1;
        for (int press = 0; press < kTabWalkPresses; ++press) {
            const std::string label = "tab_walk_" + std::to_string(press + 1);
            builder.segment(label.c_str());
            builder.nextPart();
            selectedPart = (selectedPart + 1) % 2;
            builder.expectEditorInput(
                EditorInputCheckKind::SELECTED_PART_NO_TEXT_FOCUS,
                selectedPart,
                label + "_advances_without_text_focus"
            );
            if (press == kTabWalkPresses - 1) {
                builder.expectEditorInput(
                    EditorInputCheckKind::TAB_WALK_COVERAGE,
                    -1,
                    "tab_walk_wraps_candidate_cycle"
                );
            }
        }

        builder.segment("focused_x");
        builder.clickGui(kJointRenameInputCenter);
        builder.tapKey(IRInput::kKeyButtonX);
        builder.tapKey(IRInput::kKeyButtonDelete);
        builder.expectEditorInput(
            EditorInputCheckKind::TEXT_CAPTURED_X,
            selectedPart,
            "focused_x_edits_text_without_toggling_symmetry"
        );
        builder.expectPartCount(2, "focused_delete_does_not_remove_part");

        builder.segment("tab_releases_focus");
        builder.tapKey(IRInput::kKeyButtonTab);
        builder.expectEditorInput(
            EditorInputCheckKind::TEXT_FOCUS_RELEASED,
            selectedPart,
            "tab_releases_text_focus_without_selecting_part"
        );

        builder.segment("x_command_resumes");
        builder.tapKey(IRInput::kKeyButtonX);
        builder.expectEditorInput(
            EditorInputCheckKind::X_SYMMETRY_ENABLED,
            selectedPart,
            "x_toggles_symmetry_after_capture_clears"
        );
        return builder.finish();
    }
    case Id::PART_SIZES: {
        Builder builder("part_sizes", sceneSize, sceneOrigin);
        constexpr int kStem = 0;
        constexpr int kFrame = 1;
        static constexpr int kAllWorkspace = 4;
        const IRMath::ivec3 stemSize(3, 3, 8);
        const IRMath::ivec3 frameSize(5, 5, 1);
        constexpr float kTolerance = 0.001f;

        builder.segment("all_workspace_stepper");
        builder.clickGui(IRMath::vec2(partSizeStepPos(0, 1) + kIntegerStepSize / 2));

        builder.segment("stem");
        builder.setPartSize(stemSize);
        builder.addVoxelPart();
        builder.expectPartExtent(kStem, stemSize, "stem_created_at_slider_size");
        // A part's translation is the middle of its box: its seated minimum
        // corner (-1.5, -1.5, -4) plus (size - 1) / 2.
        builder.expectPartTransform(
            kStem,
            IRMath::vec3(-0.5f, -0.5f, -0.5f),
            kTolerance,
            true,
            "stem_seated_by_its_own_extent"
        );

        builder.segment("frame");
        builder.setPartSize(frameSize);
        builder.addVoxelPart();
        builder.expectPartExtent(kFrame, frameSize, "frame_created_at_slider_size");
        builder.expectPartTransform(
            kFrame,
            IRMath::vec3(-0.5f, -0.5f, 3.0f),
            kTolerance,
            true,
            "frame_seated_by_its_own_extent"
        );
        builder.expectPartExtent(kStem, stemSize, "sliders_do_not_resize_the_stem");

        builder.segment("mirror_frame");
        builder.enableSymmetry(true, false, false);
        builder.expectMirrorOffsets(IRMath::vec3(2.0f, 0.0f, 0.0f), "mirror_seated_on_frame");

        builder.segment("mirror_stem");
        builder.nextPart();
        builder.expectMirrorOffsets(IRMath::vec3(1.0f, 0.0f, 0.0f), "mirror_reseated_on_stem");

        // Mask index 4 is cell (4, 0) at the scene's stride and cell (1, 1) at
        // the stem's stride of 3, in both masks: a stamp that read the masks
        // at the stem's stride would fill stem cell (1, 1, 1).
        const IRMath::ivec2 loftCell(4, 0);
        const IRMath::ivec3 aliasedStemCell(1, 1, 1);
        builder.segment("loft_paint");
        builder.toggleLoftMode();
        builder.clickLoftCell(LoftMask::XZ, loftCell);
        builder.clickLoftCell(LoftMask::YZ, loftCell);
        builder.expectLoftMask(LoftMask::XZ, loftCell, true, "loft_front_cell_painted");
        builder.expectLoftMask(LoftMask::YZ, loftCell, true, "loft_side_cell_painted");

        builder.segment("loft_stamp");
        builder.stampLoft();
        builder.toggleLoftMode();
        builder.expectPartOccupancy(
            kStem,
            aliasedStemCell,
            false,
            "loft_refuses_a_part_off_the_scene_size"
        );

        builder.segment("save");
        builder.save();
        builder.segment("clear");
        builder.clearEntityScene();
        builder.segment("load");
        builder.reload();
        builder.expectPartExtent(kStem, stemSize, "stem_extent_survives_reload");
        builder.expectPartExtent(kFrame, frameSize, "frame_extent_survives_reload");
        Recipe recipe = builder.finish();
        recipe.segments_.front().assertions_.push_back(
            IRPrefab::GuiTest::predicate(
                &evaluateWorkspaceCheck,
                &kAllWorkspace,
                "part_size_stepper_preserves_all_workspace"
            )
        );
        return recipe;
    }
    case Id::PART_GIZMO_REACH: {
        Builder builder("part_gizmo_reach", sceneSize, sceneOrigin);
        const IRMath::ivec3 center(sceneSize.x / 2, sceneSize.y / 2, sceneSize.z / 2);
        const IRMath::vec3 pivot = detail::partPivot(sceneSize, sceneOrigin);
        const IRMath::vec3 movedOnce = pivot + detail::kGizmoDragPartDelta;
        const IRMath::vec3 movedTwice = movedOnce + detail::kGizmoDragPartDelta;
        const IRMath::vec3 turnedXGrabOffset = spatialView ? detail::kGizmoDragFarGrabOffsetSpatial
                                                           : detail::kGizmoDragFarGrabOffsetLegacy;

        builder.segment("bake_center");
        builder.addVoxelPart();
        builder.bakeSphere(detail::kFirstWriteBlobRadius);
        builder.expectPartOccupancy(0, center, true, "centre_cell_authored");
        builder.expectPartTransform(0, pivot, 0.25f, true, "baked_part_at_its_pivot");

        // Every drag below is a gizmo drag, so the session stays in transform
        // mode from here on.
        builder.segment("drag_x");
        builder.toggleTransformMode();
        builder.dragPartGizmo(
            pivot + detail::kGizmoDragGrabOffset,
            pivot + detail::kGizmoDragGrabOffset + detail::kGizmoDragPull,
            detail::kGizmoDragPartDelta
        );
        builder.expectPartTransform(0, movedOnce, 0.25f, true, "baked_part_moved_by_x_arrow");

        builder.segment("undo_x_drag");
        builder.chordKey(IRInput::kKeyButtonLeftControl, IRInput::kKeyButtonZ);
        builder.expectPartTransform(0, pivot, 0.25f, true, "one_undo_restores_whole_x_drag");
        builder.expectPartOccupancy(0, center, true, "transform_undo_keeps_authored_voxels");
        builder.segment("redo_x_drag");
        builder.chordKey(IRInput::kKeyButtonLeftControl, IRInput::kKeyButtonY);
        builder.expectPartTransform(0, movedOnce, 0.25f, true, "one_redo_restores_whole_x_drag");

        // A segment opens at yaw 0, so the turn and its drag share one. Only
        // world-aimed drags are valid while the camera is turned.
        builder.segment("drag_x_turned");
        builder.tapKey(IRInput::kKeyButtonQ);
        builder.dragPartGizmo(
            movedOnce + turnedXGrabOffset,
            movedOnce + turnedXGrabOffset + detail::kGizmoDragPull,
            detail::kGizmoDragPartDelta
        );
        builder.expectPartTransform(0, movedTwice, 0.25f, true, "baked_part_moved_at_a_turn");

        // COPY YAW turns each copy that much further than the one before it,
        // so the second of two copies, across the ring from the first, is the
        // turned one. The array selects it.
        constexpr int kCopies = 2;
        constexpr float kCopyYawDegrees = 60.0f;
        constexpr float kYawToleranceDegrees = 0.01f;
        const IRMath::vec3 copyPivot = movedTwice - IRMath::vec3(4.0f, 0.0f, 0.0f);
        builder.segment("array");
        builder.applyRadialArray(kCopies, kArrayDefaultRadius, static_cast<int>(kCopyYawDegrees));
        builder.expectPartCount(kCopies + 1, "two_copies_plus_source");
        builder.expectPartYaw(kCopies, kCopyYawDegrees, kYawToleranceDegrees, "last_copy_turned");
        builder.expectPartYaw(0, 0.0f, kYawToleranceDegrees, "source_unturned");
        builder.expectPartOccupancy(1, center, true, "copy_carries_the_blob");
        builder.expectPartTransform(kCopies, copyPivot, 0.25f, true, "last_copy_at_its_pivot");

        builder.segment("drag_z_turned_part", detail::kGizmoDragZoomZ);
        builder.dragPartGizmo(
            copyPivot + detail::kGizmoDragGrabOffsetZ,
            copyPivot + detail::kGizmoDragGrabOffsetZ + detail::kGizmoDragPullZ,
            detail::kGizmoDragPartDeltaZ
        );
        builder.expectPartTransform(
            kCopies,
            copyPivot + detail::kGizmoDragPartDeltaZ,
            0.25f,
            true,
            "turned_copy_moved_by_z_arrow"
        );
        // Cancel a second live Z drag, then undo the previous committed drag.
        // This proves Escape restores the press pose and adds no history entry.
        // All remaining checks read real transforms; no later voxel aim relies
        // on the builder's deliberately history-free pose model.
        const IRMath::vec3 movedCopy = copyPivot + detail::kGizmoDragPartDeltaZ;
        builder.segment("hold_z_for_cancel", detail::kGizmoDragZoomZ);
        builder.holdPartGizmo(
            movedCopy + detail::kGizmoDragGrabOffsetZ,
            movedCopy + detail::kGizmoDragGrabOffsetZ + detail::kGizmoDragPullZ,
            detail::kGizmoDragPartDeltaZ
        );
        builder.expectGizmoDragActive(true, "cancel_probe_has_live_drag");
        builder.expectPartTransform(
            kCopies,
            movedCopy + detail::kGizmoDragPartDeltaZ,
            0.25f,
            true,
            "cancel_probe_moved_before_escape"
        );
        builder.segment("cancel_z_drag", detail::kGizmoDragZoomZ);
        builder.tapKey(IRInput::kKeyButtonEscape);
        builder.expectGizmoDragActive(false, "escape_ends_transform_drag");
        builder.expectPartTransform(
            kCopies,
            movedCopy,
            0.25f,
            true,
            "escape_restores_transform_press_pose"
        );
        builder.segment("release_cancelled_z_drag", detail::kGizmoDragZoomZ);
        builder.releasePartGizmo();
        builder.expectPartTransform(
            kCopies,
            movedCopy,
            0.25f,
            true,
            "release_does_not_commit_cancelled_drag"
        );
        builder.segment("undo_z_after_cancel", detail::kGizmoDragZoomZ);
        builder.chordKey(IRInput::kKeyButtonLeftControl, IRInput::kKeyButtonZ);
        builder.expectPartTransform(
            kCopies,
            copyPivot,
            0.25f,
            true,
            "cancel_added_no_transform_history_entry"
        );
        builder.segment("redo_z_after_cancel", detail::kGizmoDragZoomZ);
        builder.chordKey(IRInput::kKeyButtonLeftControl, IRInput::kKeyButtonY);
        builder.expectPartTransform(
            kCopies,
            movedCopy,
            0.25f,
            true,
            "redo_restores_committed_drag_after_cancel"
        );
        return builder.finish();
    }
    case Id::PART_RING_TURN: {
        Builder builder("part_ring_turn", sceneSize, sceneOrigin);
        const IRMath::vec3 pivot = detail::partPivot(sceneSize, sceneOrigin);
        // The two idle frames differ only in transform mode: the gizmo is drawn
        // dimmed, then at its own colours, on the same texels.
        builder.segment("idle_dimmed");
        builder.addVoxelPart();
        builder.expectGizmoHandleTexels("dimmed_gizmo_drawn");
        builder.segment("idle_transform");
        builder.toggleTransformMode();
        builder.expectGizmoHandleTexelsUnchanged("transform_mode_keeps_gizmo_texels");

        // A ring drag composes onto the press-time rotation, so each ring is
        // dragged on a part of its own, unturned at the press. Every part is
        // seated on the one pivot and only the selected one carries a gizmo.
        int part = 0;
        for (const detail::RingTurn &turn : detail::kRingTurns) {
            builder.segment(turn.segment_);
            if (part > 0)
                builder.addVoxelPart();
            builder.dragPartGizmo(pivot + turn.grab_, pivot + turn.release_, IRMath::vec3(0.0f));
            builder.expectPartTurnAxis(part, turn.axis_, detail::kRingTurnMinDegrees, turn.name_);
            ++part;
        }

        builder.segment("all_turned");
        builder.expectPartCount(part, "one_part_per_ring");
        part = 0;
        for (const detail::RingTurn &turn : detail::kRingTurns) {
            builder.expectPartTurnAxis(part, turn.axis_, detail::kRingTurnMinDegrees, turn.held_);
            ++part;
        }

        // Leaving transform mode under a held drag ends it where it is: the part
        // keeps the turn applied so far.
        const detail::RingTurn &held = detail::kRingTurns[0];
        builder.segment("hold_ring");
        builder.addVoxelPart();
        builder.holdPartGizmo(pivot + held.grab_, pivot + held.release_, IRMath::vec3(0.0f));
        builder.expectGizmoDragActive(true, "ring_drag_active_while_held");
        builder.segment("leave_transform_mid_drag");
        builder.toggleTransformMode();
        builder.expectGizmoDragActive(false, "leaving_transform_mode_ends_drag");
        builder.expectPartTurnAxis(
            part,
            held.axis_,
            detail::kRingTurnMinDegrees,
            "ended_drag_keeps_its_turn"
        );
        builder.segment("release_ring");
        builder.releasePartGizmo();
        builder.expectGizmoDragActive(false, "release_after_ended_drag_starts_nothing");
        return builder.finish();
    }
    case Id::PARTS_SCROLL: {
        Builder builder("parts_scroll", sceneSize, sceneOrigin);
        constexpr int kCopies = 6;
        constexpr int kParts = kCopies + 1;
        constexpr int kLastPart = kParts - 1;
        const int rows = partsListVisibleRows();
        const int maxTop = kParts - rows;
        if (maxTop < 1) {
            builder.recordError(
                "parts_scroll needs more parts than the PARTS list has rows (" +
                std::to_string(kParts) + " parts, " + std::to_string(rows) + " rows)"
            );
            return builder.finish();
        }
        const IRMath::vec2 listCenter = partsListRowCenterGuiTrixel(rows / 2);
        // The array copies the source's baked blob into every copy, so the
        // scene wheel has a face on the selected copy to park the cursor on:
        // the empty cell in front of the blob.
        const IRMath::ivec3 center(sceneSize.x / 2, sceneSize.y / 2, sceneSize.z / 2);
        const IRMath::ivec3 blobFront = center + IRMath::ivec3(0, 0, -2);
        const IRMath::ivec3 inFrontOfBlob = center + IRMath::ivec3(0, 0, -3);

        builder.segment("bake_source");
        builder.addVoxelPart();
        builder.bakeSphere(detail::kFirstWriteBlobRadius);

        builder.segment("array");
        builder.applyRadialArray(kCopies);
        builder.expectPartCount(kParts, "array_overflows_the_list");
        builder.expectPartOccupancy(kLastPart, blobFront, true, "copy_carries_baked_blob");
        builder.expectSelectedPartVisible(kLastPart, "selected_row_visible_after_array");

        builder.segment("first");
        builder.wheelGui(listCenter, -(maxTop + 1));
        builder.selectPartThroughList(0, 0);
        builder.expectSelectedPartVisible(0, "first_part_selected_through_list");

        builder.segment("last");
        builder.wheelGui(listCenter, maxTop + 1);
        builder.selectPartThroughList(rows - 1, kLastPart);
        builder.expectSelectedPartVisible(kLastPart, "last_part_selected_through_list");

        builder.segment("list_wheel");
        builder.wheelGui(listCenter, -1);
        builder.expectPartsListTop(maxTop - 1, "list_wheel_scrolls_one_row");
        builder.expectCameraZoom(kSessionZoom, true, "list_wheel_keeps_zoom");

        builder.segment("scene_wheel");
        builder.wheelScene(inFrontOfBlob, -1);
        builder.expectCameraZoom(kSessionZoom, false, "scene_wheel_zooms");
        return builder.finish();
    }
    case Id::PART_MODE_CYCLE: {
        Builder builder("part_mode_cycle", sceneSize, sceneOrigin);
        const IRMath::ivec3 center(sceneSize.x / 2, sceneSize.y / 2, sceneSize.z / 2);
        const IRMath::ivec3 blobFront = center + IRMath::ivec3(0, 0, -2);
        using IRComponents::RotationMode;

        builder.segment("grid");
        builder.addVoxelPart();
        builder.expectPartAnchor(0, IRComponents::EntityAnchor::CENTER, "ctrl_p_part_is_center");
        builder.expectCanvasCount(0, "grid_has_no_private_canvas");
        builder.expectRotationMode(0, RotationMode::GRID, "part_starts_grid");

        builder.segment("bake");
        builder.bakeSphere(detail::kFirstWriteBlobRadius);
        builder.expectPartOccupancy(0, blobFront, true, "blob_baked");

        builder.segment("detached");
        builder.tapKey(IRInput::kKeyButtonM);
        builder.expectCanvasCount(1, "detached_allocates_private_canvas");
        builder.expectRotationMode(0, RotationMode::DETACHED, "part_cycles_to_detached");

        builder.segment("detached_twin");
        builder.chordKey(IRInput::kKeyButtonLeftControl, IRInput::kKeyButtonM);
        builder.expectCanvasCount(2, "revox_twin_of_detached_part_owns_canvas");
        builder.expectRotationMode(0, RotationMode::DETACHED, "twin_does_not_change_authored_mode");

        builder.segment("detached_twin_off");
        builder.chordKey(IRInput::kKeyButtonLeftControl, IRInput::kKeyButtonM);
        builder.expectCanvasCount(1, "twin_toggle_releases_twin_canvas");

        builder.segment("revox");
        builder.tapKey(IRInput::kKeyButtonM);
        builder.expectCanvasCount(1, "revox_keeps_private_canvas");
        builder.expectRotationMode(0, RotationMode::DETACHED_REVOXELIZE, "part_cycles_to_revox");
        builder.expectPartModeDropdown(
            RotationMode::DETACHED_REVOXELIZE,
            "dropdown_follows_the_cycle"
        );

        builder.segment("revox_array");
        builder.applyRadialArrayToLiveScene(3);
        builder.expectPartCount(4, "revox_array_copies_created");
        builder.expectCanvasCount(4, "revox_array_copies_allocate_canvases");
        builder.expectRotationMode(
            3,
            RotationMode::DETACHED_REVOXELIZE,
            "revox_array_copy_reconciles_canvas"
        );
        builder
            .expectPartAnchor(3, IRComponents::EntityAnchor::CENTER, "revox_array_copy_is_center");

        builder.segment("revox_array_undo");
        builder.chordKey(IRInput::kKeyButtonLeftControl, IRInput::kKeyButtonZ);
        builder.expectPartCount(1, "revox_array_undo_restores_source");
        builder.expectCanvasCount(1, "revox_array_undo_releases_copy_canvases");

        builder.segment("save");
        builder.save();
        builder.expectManifestContains("anchor = 1,", "manifest_states_center_anchor");
        builder.segment("clear");
        builder.clearEntityScene();
        builder.expectPartCount(0, "scene_cleared");
        builder.expectCanvasCount(0, "clear_releases_private_canvas");
        builder.segment("load");
        builder.reload();
        builder.expectPartCount(1, "revox_part_reloaded");
        builder.expectCanvasCount(1, "reloaded_revox_part_owns_canvas");
        builder.expectRotationMode(0, RotationMode::DETACHED_REVOXELIZE, "revox_mode_reloaded");
        builder.expectPartAnchor(0, IRComponents::EntityAnchor::CENTER, "center_anchor_reloaded");
        builder.expectPartOccupancy(0, blobFront, true, "baked_cell_reloaded");

        builder.segment("grid_return");
        builder.tapKey(IRInput::kKeyButtonM);
        builder.expectCanvasCount(0, "grid_releases_private_canvas");
        builder.expectRotationMode(0, RotationMode::GRID, "part_cycles_back_to_grid");
        return builder.finish();
    }
    case Id::CORNER_PART_REVOX_REFUSED: {
        Builder builder("corner_part_revox_refused", sceneSize, sceneOrigin);
        using IRComponents::RotationMode;

        builder.segment("grid");
        builder.expectPartAnchor(0, IRComponents::EntityAnchor::CORNER, "setup_part_is_corner");
        builder.expectCanvasCount(0, "grid_has_no_private_canvas");
        builder.expectRotationMode(0, RotationMode::GRID, "part_starts_grid");

        builder.segment("dropdown_detached");
        builder.selectPartMode(RotationMode::DETACHED);
        builder.expectCanvasCount(1, "dropdown_detached_allocates_private_canvas");
        builder.expectRotationMode(0, RotationMode::DETACHED, "dropdown_selects_detached");
        builder.expectPartModeDropdown(RotationMode::DETACHED, "dropdown_shows_detached");

        builder.segment("twin");
        builder.chordKey(IRInput::kKeyButtonLeftControl, IRInput::kKeyButtonM);
        builder.expectCanvasCount(1, "twin_of_corner_part_previews_grid");

        builder.segment("twin_off");
        builder.chordKey(IRInput::kKeyButtonLeftControl, IRInput::kKeyButtonM);
        builder.expectCanvasCount(1, "twin_toggle_keeps_part_canvas");

        builder.segment("dropdown_revox");
        builder.selectPartMode(RotationMode::DETACHED_REVOXELIZE);
        builder.expectRotationMode(0, RotationMode::DETACHED, "dropdown_revox_request_refused");
        builder.expectCanvasCount(1, "refused_request_keeps_canvas_count");
        builder.expectPartModeDropdown(RotationMode::DETACHED, "dropdown_resyncs_to_prior_mode");

        builder.segment("m_skips_revox");
        builder.tapKey(IRInput::kKeyButtonM);
        builder.expectCanvasCount(0, "m_from_detached_releases_canvas");
        builder.expectRotationMode(0, RotationMode::GRID, "m_from_detached_reaches_grid");
        builder.expectPartModeDropdown(RotationMode::GRID, "dropdown_shows_grid");
        return builder.finish();
    }
    case Id::MODULE_LOADED:
        return detail::buildModuleLoaded(sceneSize, sceneOrigin, moduleSpec, moduleView);
    case Id::COMPONENT_ATTACH:
    case Id::COMPONENT_FIELD_PAGE:
    case Id::COMPONENT_FIELD_KEY:
        return detail::buildComponentAttach(sceneSize, sceneOrigin, componentSpec, moduleView);
    case Id::COMPOSITE_PROOF:
        return detail::buildCompositeProof(sceneSize, sceneOrigin, proofSpec, moduleView);
    case Id::COUNT:
    case Id::NONE:
        break;
    }
    return Recipe{};
}

} // namespace IRVoxelEditor::Session

#endif /* IR_VOXEL_EDITOR_SESSIONS_H */
