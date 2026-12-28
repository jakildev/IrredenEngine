#include "session_checks.hpp"

#include "../editor_actions.hpp"
#include "../editor_operations.hpp"

#include <irreden/ir_platform.hpp>
#include <irreden/render/components/component_velocity_2d_iso.hpp>
#include <irreden/render/help_overlay.hpp>
#include <irreden/render/layout.hpp>
#include <irreden/render/systems/system_gizmo_drag.hpp>

using namespace IRComponents;
using namespace IRMath;

namespace IRVoxelEditor {

namespace {

using EventType = IRVideo::GuiInputEvent::Type;

// Scripted palette-click: move cursor to a palette swatch, press, release.
// frameOffset_ = 0: move; 1: press; 2: release — settle then captures.
constexpr IRVideo::GuiInputEvent kPaletteClickEvents[] = {
    {0, EventType::MOVE, IRMath::ivec2(200, 300)},
    {1, EventType::PRESS, IRMath::ivec2(200, 300), IRMath::vec2(0.0f), IRInput::kMouseButtonLeft},
    {2, EventType::RELEASE, IRMath::ivec2(200, 300), IRMath::vec2(0.0f), IRInput::kMouseButtonLeft},
};

// Scripted GUI-assert click: park the cursor over the LAYERS-panel
// list, press, release. The cursor stays put through capture so the hover
// assertion still reads it; the latch catches the one-frame click-fire. The
// list is a large, child-free hover target so the small screen→GUI-trixel
// offset can't push the cursor off it.
constexpr IRVideo::GuiInputEvent kGuiAssertEvents[] = {
    {0, EventType::MOVE, IRMath::ivec2(190, 284)},
    {1, EventType::PRESS, IRMath::ivec2(190, 284), IRMath::vec2(0.0f), IRInput::kMouseButtonLeft},
    {2, EventType::RELEASE, IRMath::ivec2(190, 284), IRMath::vec2(0.0f), IRInput::kMouseButtonLeft},
};

// Scripted scene-pick: move the cursor over the 3D scene (right of
// the left-column GUI panels), so PICKS_VOXEL casts a ray onto a scene voxel —
// the regression net for the screen→world picking alignment.
constexpr IRVideo::GuiInputEvent kPickVoxelEvents[] = {
    {0, EventType::MOVE, IRMath::ivec2(800, 450)},
};

// --- Mechanism probes ----------------------------------------------
// Prove the auto-authoring premise the session infrastructure rests on:
// keyboard→command dispatch, world→screen click mapping, and camera/frame
// shortcut isolation — all through the live GUI harness on the seed scene.
// These shots append after the stable framings so existing labels and the
// screen→world regression baseline (kPickVoxelShotIndex) stay untouched.

// Probe 1 — keyboard→command dispatch: hold Ctrl, tap S, release. The editor's
// Ctrl+S handler writes data/editor_scene/scene_frame_0.vxs; the runner checks
// the file exists post-run (no screen mapping needed — the lowest-risk probe).
// Ctrl leads S by two frames so the modifier is held when the S press drains.
constexpr IRVideo::GuiInputEvent kProbeSaveEvents[] = {
    {0, EventType::PRESS, IRMath::ivec2(0), IRMath::vec2(0.0f), IRInput::kKeyButtonLeftControl},
    {2, EventType::PRESS, IRMath::ivec2(0), IRMath::vec2(0.0f), IRInput::kKeyButtonS},
    {3, EventType::RELEASE, IRMath::ivec2(0), IRMath::vec2(0.0f), IRInput::kKeyButtonS},
    {4, EventType::RELEASE, IRMath::ivec2(0), IRMath::vec2(0.0f), IRInput::kKeyButtonLeftControl},
};

// Ctrl+S again, but Ctrl comes back up BEFORE S does. The press was
// shadowed, so neither pan half may fire — and the release frame, which sees no
// modifier at all, is the one the old frame-local rule could not reach.
constexpr IRVideo::GuiInputEvent kProbeSaveCtrlFirstEvents[] = {
    {0, EventType::PRESS, IRMath::ivec2(0), IRMath::vec2(0.0f), IRInput::kKeyButtonLeftControl},
    {2, EventType::PRESS, IRMath::ivec2(0), IRMath::vec2(0.0f), IRInput::kKeyButtonS},
    {3, EventType::RELEASE, IRMath::ivec2(0), IRMath::vec2(0.0f), IRInput::kKeyButtonLeftControl},
    {4, EventType::RELEASE, IRMath::ivec2(0), IRMath::vec2(0.0f), IRInput::kKeyButtonS},
};

// The mirror case: a BARE S press starts the pan, then Ctrl arrives mid-hold.
// The pan must actually run while S is down and must stop on release. A
// `blockedModifiers` mask on the pair is unbalanced in exactly this direction —
// live Ctrl rejects the release row and strands the start — so this shot is the
// lock that keeps the S pair riding the suite unmasked.
constexpr IRVideo::GuiInputEvent kProbePanThenCtrlEvents[] = {
    {0, EventType::PRESS, IRMath::ivec2(0), IRMath::vec2(0.0f), IRInput::kKeyButtonS},
    {2, EventType::PRESS, IRMath::ivec2(0), IRMath::vec2(0.0f), IRInput::kKeyButtonLeftControl},
    {3, EventType::RELEASE, IRMath::ivec2(0), IRMath::vec2(0.0f), IRInput::kKeyButtonS},
    {4, EventType::RELEASE, IRMath::ivec2(0), IRMath::vec2(0.0f), IRInput::kKeyButtonLeftControl},
};

constexpr IRVideo::GuiInputEvent kProbeADEvents[] = {
    {0, EventType::PRESS, IRMath::ivec2(0), IRMath::vec2(0.0f), IRInput::kKeyButtonA},
    {1, EventType::RELEASE, IRMath::ivec2(0), IRMath::vec2(0.0f), IRInput::kKeyButtonA},
};

// F1 toggles the help overlay. The overlay builds its text lazily on
// the first open, so the open shot is the only place an assertion can read what
// it actually rendered; a second press on the following shot closes it again so
// the probe shots below run against a hidden overlay and an unpainted GUI
// canvas.
constexpr IRVideo::GuiInputEvent kHelpOverlayOpenEvents[] = {
    {0, EventType::PRESS, IRMath::ivec2(0), IRMath::vec2(0.0f), IRInput::kKeyButtonF1},
    {1, EventType::RELEASE, IRMath::ivec2(0), IRMath::vec2(0.0f), IRInput::kKeyButtonF1},
};

constexpr IRVideo::GuiInputEvent kHelpOverlayCloseEvents[] = {
    {0, EventType::PRESS, IRMath::ivec2(0), IRMath::vec2(0.0f), IRInput::kKeyButtonF1},
    {1, EventType::RELEASE, IRMath::ivec2(0), IRMath::vec2(0.0f), IRInput::kKeyButtonF1},
};

// Probe 2 (the gate) — world→screen mapping accuracy. Eight central seed
// ground-plane cells (local z == size-1); each probe shot moves the cursor to
// the pixel IRRender::worldPos3DToMouseScreenPx computes for the cell centre,
// then a PICKS_VOXEL assertion checks the ray hit that world voxel. Cells stay
// near the plane centre so all project on-screen at zoom 1.0. The move pixel is
// filled at shot-run time in onGuiAssertFrame (needs the shot's live camera
// state), so editor.probeMapMoves_ is mutable, not constexpr.
constexpr IRMath::ivec3 kProbeMapLocalCells[kProbeMapCount] = {
    {4, 4, 15},
    {11, 11, 15},
    {4, 11, 15},
    {11, 4, 15},
    {7, 7, 15},
    {8, 8, 15},
    {5, 9, 15},
    {9, 5, 15},
};
// The i-th probe-map cell snapped into the live scene bounds so the probe
// stays valid under --scene-size: z rides the ground plane (local z ==
// size.z-1), and x/y clamp into the live footprint. The stored cells target a
// 16³ grid (x/y up to 11), so a --scene-size narrower than 12 in x or y would
// otherwise push them off-grid; clamping collapses those onto the nearest edge
// cell (a valid ground cell that still projects on-screen), trading probe
// coverage for a probe that asserts at any footprint. At the default 16³ every
// stored x/y is < 16 and passes through unchanged. The assertion target and the
// cursor-move pixel both go through this helper, so they always agree.
IRMath::ivec3 probeGroundCell(const EditorState &editor, int i) {
    return IRMath::ivec3(
        IRMath::min(kProbeMapLocalCells[i].x, editor.editableSceneSize_.x - 1),
        IRMath::min(kProbeMapLocalCells[i].y, editor.editableSceneSize_.y - 1),
        editor.editableSceneSize_.z - 1
    );
}

// --- Erase-fill mode probe ---------------------------------
// Verifies the erase-fill toggle through the live UI, occlusion-free: synthetic
// V flips editor.eraseMode_ ON, and a capture-frame PREDICATE assertion
// (evaluateEraseModeLabel) checks the fill-mode status label the place/erase
// system repaints each frame now reads "ERASE BOX". This exercises the whole
// control path — synthetic key → command dispatch → editor.eraseMode_ → status label —
// without a scene click, so it is immune to the seed scene's occlusion.
//
// Why not a scripted-erase-removes-a-voxel check here: the standing shot table
// runs against the demo scene, whose reference shapes and posed starter rig sit
// between the camera and the editable ground plane. The functional carve check
// lives in the Part 2c `drag_probe` session instead, which authors on a scene
// built without that furniture. The two V key events carry no pixel; the shot
// leaves erase mode ON (harmless — the trailing save / A-D probes don't read it).
constexpr IRVideo::GuiInputEvent kProbeEraseEvents[] = {
    {0, EventType::PRESS, IRMath::ivec2(0), IRMath::vec2(0.0f), IRInput::kKeyButtonV},
    {1, EventType::RELEASE, IRMath::ivec2(0), IRMath::vec2(0.0f), IRInput::kKeyButtonV},
};

constexpr int kGuiAssertShotIndex = 4;
constexpr int kPickVoxelShotIndex = 5;
// The help-overlay pair. Its assertions read state only an OPEN overlay has
// (the text it built, the glyph commands it batched), so they cannot ride the
// input-free idle shot.
constexpr int kHelpOverlayOpenShotIndex = kPickVoxelShotIndex + 1;
constexpr int kHelpOverlayClosedShotIndex = kHelpOverlayOpenShotIndex + 1;
// Mechanism / erase-fill probe shot indices. Map shots occupy
// [start, start+count); the erase probe, then the dispatch and shortcut shots
// follow. Derived from the preceding shot index so they track any reordering of
// the stable shots.
constexpr int kProbeMapShotStart = kHelpOverlayClosedShotIndex + 1;
constexpr int kProbeEraseShotIndex = kProbeMapShotStart + kProbeMapCount;
constexpr int kProbeSaveShotIndex = kProbeEraseShotIndex + 1;
constexpr int kProbeADShotIndex = kProbeSaveShotIndex + 1;
constexpr int kProbeSaveCtrlFirstShotIndex = kProbeADShotIndex + 1;
constexpr int kProbePanThenCtrlShotIndex = kProbeSaveCtrlFirstShotIndex + 1;
static_assert(
    kProbePanThenCtrlShotIndex + 1 == kGuiTestShotCount,
    "Phase 0 / Part 2b (#766) and pair-balance (#3273) probe shots must be the "
    "final standing shots"
);

// Erase-fill probe check: after synthetic V toggled erase mode
// ON, the fill-mode status label the place/erase system repaints each frame
// must read "ERASE BOX". Exercises the whole control path — synthetic key →
// command dispatch → editor.eraseMode_ → status label — with no scene click, so it is
// immune to the seed scene's occlusion.
bool evaluateEraseModeLabel(const void *context, std::string &actual) {
    const EditorState &editor = boundEditor(context);
    const std::string labelText = fillModeLabelText(editor);
    actual = "eraseMode=" + std::string(editor.eraseMode_ ? "ON" : "OFF") + " label=\"" +
             labelText + "\"";
    return editor.eraseMode_ && labelText == "ERASE BOX";
}

// The key column the help overlay is expected to render for each
// modifier-bearing binding. The overlay composes that column as
// `modifierString(requiredModifiers) + keyButtonToString(button)`, so a chord
// whose mask is left at none advertises the bare key — Ctrl+Z and bare Z would
// both read "Z", and the two save / two load bindings would read "S" and "O"
// twice. Each binding's real mask is what makes its row correct; this is what
// keeps it correct.
//
// Read out of the overlay's own `builtText()` on the F1 shot, NOT rebuilt from
// `getCommandRegistrations()`: a registry-side check only repeats the formatter
// expression, so it passes whether or not this creation has an overlay at all,
// whether it is open, and whether its text stage ever queued a glyph — none of
// which is what "the bindings appear when opened" asks.
struct ChordRow {
    const char *chord_;
    const char *name_;
};
constexpr ChordRow kExpectedChordRows[] = {
    {"CTRL+Z", "UNDO"},
    {"Z", "MIRROR Z"},
    {"CTRL+S", "SAVE SCENE"},
    {"SHIFT+CTRL+S", "SAVE AS / LEGACY RIG SAVE"},
    {"CTRL+O", "LOAD SCENE"},
    {"SHIFT+CTRL+O", "LOAD RIG"},
    {IRPlatform::kIsMacOS ? "CTRL+OPTION+Y" : "CTRL+ALT+Y", "ROTATIONAL SYMMETRY"},
};
// Splits one overlay row into its key column and command name.
// `System<HELP_OVERLAY>::buildText` lays a row out as
// `<key><pad to a fixed width> <NAME>[ - <DESCRIPTION>]`, and a key column never
// contains a space, so the first space ends it and the name runs to the " - "
// separator. Parsed rather than re-derived from kHelpOverlayBindingColumnChars:
// a widened gutter is a layout change, not a regression in what this asserts.
// Returns false for the header and blank lines, which have no key column.
bool splitOverlayRow(const std::string &line, std::string &key, std::string &name) {
    const std::size_t keyEnd = line.find(' ');
    if (keyEnd == 0 || keyEnd == std::string::npos)
        return false;
    const std::size_t nameStart = line.find_first_not_of(' ', keyEnd);
    if (nameStart == std::string::npos)
        return false;
    const std::size_t descStart = line.find(" - ", nameStart);
    key = line.substr(0, keyEnd);
    name = line.substr(
        nameStart,
        descStart == std::string::npos ? std::string::npos : descStart - nameStart
    );
    return true;
}

// Visibility is the flag the F1 command flips; the glyph count is the evidence
// the overlay acted on it. `dispatchGuiText` drains the command vector as it
// uploads, so `lastGlyphCommandCount()` is the only after-the-fact proof the
// overlay queued geometry rather than merely believing itself visible — and it
// is exactly 0 on the closed shot, which is what shows the text is gone from the
// canvas rather than still painted under a cleared flag.
bool evaluateOverlayVisibility(const void *context, std::string &actual) {
    const bool expected = boundCheck<bool>(context).check_;
    const bool visible = IRPrefab::HelpOverlay::isVisible();
    actual = visible ? "visible" : "hidden";
    return visible == expected;
}

bool evaluateOverlayGlyphsBatched(const void *context, std::string &actual) {
    const bool expectGlyphs = boundCheck<bool>(context).check_;
    const int count = IRPrefab::HelpOverlay::lastGlyphCommandCount();
    actual = "glyphCommands=" + std::to_string(count);
    return expectGlyphs ? count > 0 : count == 0;
}

constexpr bool kOverlayExpectVisible = true;
constexpr bool kOverlayExpectHidden = false;

// Camera-velocity balance across the three chord probes below. S is both "pan
// the camera down" and the Ctrl+S save chord, so the pan pair's two halves must
// fire together or the camera pans forever — `CommandManager` admits a bare
// start/end pair once at the press for exactly that reason, and these
// assertions are what hold it to the promise from the creation side.
//
// Shared body of the three balance predicates: the S pan pair accumulates into
// `C_Velocity2DIso` with `-=` on press and `+=` on release, so a leftover half
// reads as a stuck +/-20 here.
bool cameraVelocityIsZero(std::string &actual) {
    const IRMath::vec2 velocity =
        IREntity::getComponent<IRComponents::C_Velocity2DIso>("camera").velocity_;
    actual = "camera velocity = (" + std::to_string(velocity.x) + ", " +
             std::to_string(velocity.y) + ")";
    return IRMath::abs(velocity.x) < 0.001f && IRMath::abs(velocity.y) < 0.001f;
}

bool evaluateCameraVelocityBalanced(const void *, std::string &actual) {
    return cameraVelocityIsZero(actual);
}

// Ctrl released before S. Same expectation, different ordering: the
// shadowed press must not leave a live release behind even though the release
// frame itself sees no modifier.
bool evaluateCtrlFirstReleaseBalanced(const void *, std::string &actual) {
    return cameraVelocityIsZero(actual);
}

// Bare start, Ctrl mid-hold. Both halves of the claim are asserted: the
// pan ran (peak > 0 while S was down) and then stopped (velocity 0 after).
bool evaluatePanThenCtrlBalanced(const void *context, std::string &actual) {
    const EditorState &editor = boundEditor(context);
    const bool stopped = cameraVelocityIsZero(actual);
    actual = "peak pan speed = " + std::to_string(editor.probePanPeakSpeed_) + ", " + actual;
    return editor.probePanPeakSpeed_ > 0.001f && stopped;
}

} // namespace

// GUI-test shot table covering stable render framings plus the scripted-click
// shots; render-verify matches its references by these labels.
// The k*ShotIndex constants below select the assertion-bearing shots.
void buildStandingShots(EditorState &editor) {
    editor.standingShots_ = std::to_array<IRVideo::GuiTestShot>({
        {{1.0f, IRMath::vec2(0.0f), 0.0f, "editor_idle"}, nullptr, 0},
        {{1.0f, IRMath::vec2(0.0f), 0.0f, "editor_palette_click"}, kPaletteClickEvents, 3},
        {{0.75f, IRMath::vec2(0.0f), 0.0f, "editor_zoom_out"}, nullptr, 0},
        {{1.5f, IRMath::vec2(0.0f), 0.0f, "editor_zoom_in"}, nullptr, 0},
        {{1.0f, IRMath::vec2(0.0f), 0.0f, "editor_gui_assert"}, kGuiAssertEvents, 3},
        {{1.0f, IRMath::vec2(0.0f), 0.0f, "editor_pick_voxel"}, kPickVoxelEvents, 1},
        // Help-overlay open/closed pair, ahead of the probe shots so the
        // close half restores the hidden state they expect.
        {{1.0f, IRMath::vec2(0.0f), 0.0f, "editor_help_overlay_open"}, kHelpOverlayOpenEvents, 2},
        {{1.0f, IRMath::vec2(0.0f), 0.0f, "editor_help_overlay_closed"},
         kHelpOverlayCloseEvents,
         2},
        // Mechanism probes, appended after the stable shots so their indices
        // stay fixed. The eight mapping-accuracy shots come first (clean read-only
        // picks), then the Ctrl+S dispatch and camera-shortcut shots.
        {{2.0f, IRMath::vec2(0.0f), 0.0f, "editor_probe_map_0"}, &editor.probeMapMoves_[0], 1},
        {{2.0f, IRMath::vec2(0.0f), 0.0f, "editor_probe_map_1"}, &editor.probeMapMoves_[1], 1},
        {{2.0f, IRMath::vec2(0.0f), 0.0f, "editor_probe_map_2"}, &editor.probeMapMoves_[2], 1},
        {{2.0f, IRMath::vec2(0.0f), 0.0f, "editor_probe_map_3"}, &editor.probeMapMoves_[3], 1},
        {{2.0f, IRMath::vec2(0.0f), 0.0f, "editor_probe_map_4"}, &editor.probeMapMoves_[4], 1},
        {{2.0f, IRMath::vec2(0.0f), 0.0f, "editor_probe_map_5"}, &editor.probeMapMoves_[5], 1},
        {{2.0f, IRMath::vec2(0.0f), 0.0f, "editor_probe_map_6"}, &editor.probeMapMoves_[6], 1},
        {{2.0f, IRMath::vec2(0.0f), 0.0f, "editor_probe_map_7"}, &editor.probeMapMoves_[7], 1},
        // Erase-fill probe — placed after the read-only map shots
        // (which leave the seed scene intact) and before the state-mutating save /
        // A-D probes, so it erases from the still-seeded editable set.
        {{2.0f, IRMath::vec2(0.0f), 0.0f, "editor_probe_erase"}, kProbeEraseEvents, 2},
        {{1.0f, IRMath::vec2(0.0f), 0.0f, "editor_probe_save"}, kProbeSaveEvents, 4},
        {{1.0f, IRMath::vec2(0.0f), 0.0f, "editor_probe_ad"}, kProbeADEvents, 2},
        // Pair-balance probes. Last, because both pan the camera: the shots
        // above read the scene through a camera these would otherwise have moved.
        {{1.0f, IRMath::vec2(0.0f), 0.0f, "editor_probe_save_ctrl_first"},
         kProbeSaveCtrlFirstEvents,
         4},
        {{1.0f, IRMath::vec2(0.0f), 0.0f, "editor_probe_pan_then_ctrl"},
         kProbePanThenCtrlEvents,
         4},
    });
}

bool evaluateChordOverlayRows(const void *context, std::string &actual) {
    const std::string text = IRPrefab::HelpOverlay::builtText();
    if (text.empty()) {
        actual = "overlay text is empty — never opened, or HELP_OVERLAY is not registered";
        return false;
    }

    for (std::size_t i = 0; i < kSculptButtons.size(); ++i) {
        if (!kSculptButtons[i].shortcutNumber_)
            continue;
        const std::string prefix = std::string(kSculptToolbarActions[i].label_) + " - ";
        if (text.find(prefix) == std::string::npos) {
            actual = "missing tool description for " + std::string(kSculptToolbarActions[i].label_);
            return false;
        }
    }

    const IRPrefab::GuiRect canvas{{0, 0}, IRPrefab::Layout::guiCanvasSize()};
    const auto panel = IRPrefab::HelpOverlay::panelRect();
    if (IRPrefab::isEmpty(panel) || !IRPrefab::contains(canvas, panel)) {
        actual = "help panel extends outside the canvas";
        return false;
    }
    int lineIndex = 0;
    std::vector<std::pair<std::string, std::string>> rendered;
    for (std::size_t lineStart = 0; lineStart < text.size();) {
        const std::size_t lineEnd = text.find('\n', lineStart);
        const std::size_t lineLength =
            lineEnd == std::string::npos ? text.size() - lineStart : lineEnd - lineStart;
        const std::string line = text.substr(lineStart, lineLength);
        lineStart += lineLength + 1;
        const auto bounds = IRPrefab::HelpOverlay::textLineRect(lineIndex++);
        if (!line.empty() && (IRPrefab::isEmpty(bounds) || !IRPrefab::contains(panel, bounds))) {
            actual = "help text outside visible panel: " + line;
            return false;
        }
        std::string key;
        std::string name;
        if (!splitOverlayRow(line, key, name))
            continue;
        rendered.emplace_back(std::move(key), std::move(name));
    }
    std::string wrong;
    const auto require = [&](ChordRow row) {
        if (std::none_of(rendered.begin(), rendered.end(), [&](const auto &entry) {
                return entry.first == row.chord_ && entry.second == row.name_;
            })) {
            if (!wrong.empty())
                wrong += ", ";
            wrong += std::string(row.chord_) + " " + row.name_;
        }
    };
    for (const auto row : kExpectedChordRows)
        require(row);
    if constexpr (IRPlatform::kIsMacOS) {
        require({"CMD+Z", "UNDO"});
        require({"SHIFT+CMD+Z", "REDO"});
        require({"CMD+0", "RESET CAMERA"});
        if (boundEditor(context).documentsEnabled_) {
            require({"CMD+S", "SAVE"});
            require({"SHIFT+CMD+S", "SAVE AS"});
            require({"CMD+O", "OPEN"});
            require({"CMD+N", "NEW"});
        }
    }
    actual = wrong.empty() ? "all expected bindings present" : "missing bindings: " + wrong;
    return wrong.empty();
}

// Forwarder wired to IRVideo::GuiTestConfig::onAssertFrame_. The harness owns
// input + capture timing in engine/video; this hands each frame to the prefab
// evaluator with the shot's assertion table (engine/video can't see widgets).
void onGuiAssertFrame(EditorState &editor, int shotIndex, bool isCaptureFrame) {
    if (isCaptureFrame &&
        (editor.sessionId_ == Session::Id::PART_GIZMO_REACH ||
         (editor.sessionId_ == Session::Id::NONE && shotIndex == kGuiTestShotCount - 1))) {
        const auto *drag = IRSystem::getSystemParams<IRSystem::System<IRSystem::GIZMO_DRAG>>(
            editor.gizmoDragSystem_
        );
        const auto &stats = drag->pressStats_;
        IR_LOG_INFO(
            "GIZMO_PRESS shot={} requests={} resolved={} translated={} pixel={},{} handle={} "
            "delta={},{},{}",
            shotIndex,
            stats.requests_,
            stats.resolvedHandles_,
            stats.translated_,
            stats.pixel_.x,
            stats.pixel_.y,
            stats.handle_,
            stats.delta_.x,
            stats.delta_.y,
            stats.delta_.z
        );
    }
    if (editor.sessionId_ != Session::Id::NONE) {
        onSessionAssertFrame(editor, shotIndex, isCaptureFrame);
        return;
    }
    if (shotIndex < 0 || shotIndex >= kGuiTestShotCount)
        return;
    // Fill this probe-map shot's cursor move with the
    // pixel worldPos3DToMouseScreenPx computes for the target cell at the shot's
    // live camera state. This runs before the harness's event phase on the same
    // tick, so the frame-0 MOVE injects the freshly-computed pixel; the write is
    // idempotent across the shot's frames.
    if (shotIndex >= kProbeMapShotStart && shotIndex < kProbeMapShotStart + kProbeMapCount) {
        const int cellIndex = shotIndex - kProbeMapShotStart;
        // Derive the ground-plane z from the live scene size so the probe stays
        // valid under --scene-size (the seed plane is always local z==size.z-1);
        // at the default 16³ this is the cell's stored z==15.
        const IRMath::ivec3 cell = probeGroundCell(editor, cellIndex);
        const IRMath::vec3 worldCenter = editor.editableSceneOrigin_ + IRMath::vec3(cell);
        editor.probeMapMoves_[cellIndex].screenPx_ =
            IRRender::worldPos3DToMouseScreenPx(worldCenter);
    }
    // Sample the live pan speed while S is down, before the capture frame
    // reads the settled velocity — `evaluatePanThenCtrlBalanced` asserts both.
    if (shotIndex == kProbePanThenCtrlShotIndex && !isCaptureFrame) {
        const IRMath::vec2 velocity =
            IREntity::getComponent<IRComponents::C_Velocity2DIso>("camera").velocity_;
        editor.probePanPeakSpeed_ = IRMath::max(
            editor.probePanPeakSpeed_,
            IRMath::max(IRMath::abs(velocity.x), IRMath::abs(velocity.y))
        );
    }
    const auto &assertions = editor.shotAssertions_[shotIndex];
    IRPrefab::GuiTest::onFrame(
        editor.guiAssertLatch_,
        shotIndex,
        isCaptureFrame,
        editor.standingShots_[shotIndex].render_.label_,
        assertions.data(),
        static_cast<int>(assertions.size())
    );
}

// The standing table's assertions name runtime widget entities, so unlike the
// shots they need the widgets built. The GUI-assert shot parks the cursor on the
// layer list and clicks; the pick shot casts a ray onto the scene, and its
// expected voxel is the regression baseline for screen→world picking alignment.
void buildStandingAssertions(EditorState &editor) {
    using IRPrefab::GuiTest::predicate;
    editor.shotAssertions_[kGuiAssertShotIndex] = {
        IRPrefab::GuiTest::hovers(editor.layerList_, "layer_list_hover"),
        IRPrefab::GuiTest::clickFires(editor.layerList_, "layer_list_click"),
        IRPrefab::GuiTest::checkbox(editor.layerVisCheckbox_, true, "layer_visible"),
        IRPrefab::GuiTest::sliderValue(editor.fpsSlider_, editor.anim_.fps_, 0.5f, "fps_value"),
    };
    // The pick_voxel baseline is a specific 16³-scene voxel; it only holds at the
    // default size, so skip it under --scene-size (the probe_map assertions below
    // cover mapping accuracy at any size). Leaving the table empty makes
    // onGuiAssertFrame skip the shot cleanly.
    if (editor.editableSceneSize_ == kDefaultEditableSceneSize) {
        constexpr ivec3 kScenePickExpected{-1, -1, -1};
        editor.shotAssertions_[kPickVoxelShotIndex] = {
            IRPrefab::GuiTest::picksVoxel(kScenePickExpected, "scene_pick"),
        };
    }
    // Each probe-map shot asserts the ray landed on the
    // target cell's iso COLUMN (not the exact voxel) — mapping accuracy is a 2D
    // screen-projection property, and the seed scene's rig geometry can occlude
    // the ground cell along the aimed column. Target = scene origin + local cell
    // (integers, so exact). onGuiAssertFrame supplies the matching cursor pixel.
    for (int i = 0; i < kProbeMapCount; ++i) {
        const ivec3 target = ivec3(editor.editableSceneOrigin_) + probeGroundCell(editor, i);
        editor.shotAssertions_[kProbeMapShotStart + i] = {
            IRPrefab::GuiTest::picksIsoColumn(target, "probe_map"),
        };
    }
    // Erase-fill: the erase-fill toggle's mode + status-label check. A
    // PREDICATE assertion so it shares the harness's single GUI-ASSERT emitter
    // with every other kind.
    editor.shotAssertions_[kProbeEraseShotIndex] = {
        predicate(&evaluateEraseModeLabel, nullptr, "v_toggles_erase_mode"),
    };
    // The help overlay, opened by F1 on its own shot: it is actually
    // visible, it actually batched glyphs, and the text it built advertises every
    // modifier-bearing binding with its real chord. The closed shot is the
    // negative half — the toggle releases the overlay and the glyph count falls
    // back to 0, which is also what leaves the probe shots below unperturbed.
    editor.shotAssertions_[kHelpOverlayOpenShotIndex] = {
        predicate(&evaluateOverlayVisibility, &kOverlayExpectVisible, "overlay_visible"),
        predicate(&evaluateOverlayGlyphsBatched, &kOverlayExpectVisible, "overlay_glyphs_batched"),
        predicate(&evaluateChordOverlayRows, nullptr, "overlay_chord_rows"),
    };
    editor.shotAssertions_[kHelpOverlayClosedShotIndex] = {
        predicate(&evaluateOverlayVisibility, &kOverlayExpectHidden, "overlay_hidden"),
        predicate(
            &evaluateOverlayGlyphsBatched,
            &kOverlayExpectHidden,
            "overlay_no_glyphs_batched"
        ),
    };
    // The Ctrl+S probe must leave the camera's start/end velocity pair
    // balanced. Asserted on the save probe's own capture frame, four frames
    // after its last event, so both halves have drained.
    editor.shotAssertions_[kProbeSaveShotIndex] = {
        predicate(&evaluateCameraVelocityBalanced, nullptr, "ctrl_s_leaves_camera_balanced"),
    };
    editor.shotAssertions_[kProbeADShotIndex] = {
        predicate(
            [](const void *context, std::string &actual) {
                const int frames = boundEditor(context).anim_.frameCount();
                actual = "frames=" + std::to_string(frames);
                return frames == 1;
            },
            nullptr,
            "camera_pan_does_not_add_frame"
        ),
    };
    editor.shotAssertions_[kProbeSaveCtrlFirstShotIndex] = {
        predicate(
            &evaluateCtrlFirstReleaseBalanced,
            nullptr,
            "ctrl_released_first_leaves_camera_balanced"
        ),
    };
    editor.shotAssertions_[kProbePanThenCtrlShotIndex] = {
        predicate(&evaluatePanThenCtrlBalanced, nullptr, "bare_pan_then_ctrl_pans_then_stops"),
    };
    for (auto &assertions : editor.shotAssertions_)
        bindAssertions(editor, assertions);
}

} // namespace IRVoxelEditor
