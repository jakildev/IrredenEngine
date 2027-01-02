# Demo presentation standard — a demo explains itself in its own window

The demo suite is the engine's shop window and its worked examples, and
today a person who launches a demo learns almost nothing from the window:
no title, no description, no list of controls, no hint of what an object on
screen is. This document fixes one convention for that and names the engine
facilities that carry it. A person who launches a tracked demo should learn,
without leaving the window, what it shows, how to drive it, and where the
code is.

The standard is in force for tracked demos. Run
`python3 scripts/lint_demo_presentation.py` and
`python3 scripts/presentation-verify.py --all`. Only tools can carry baseline debt.
§"Decisions" records the owner's decisions.

The standard is delivered as manifest keys, one stage suite and one
hover-help prefab. It is not a demo framework: it owns no scene, no `main`,
no shot table and no argument parsing, in line with
[`creation-harness.md`](creation-harness.md). That document left "whether
every demo gets F1 and F3" as a product call. This standard is that call,
for two of three tiers.

## Survey — what exists and where the gaps are

Read at `453f86d1a`. The engine already ships most of the machinery. What is
missing is adoption, one shared convention, and four small facilities.

### Already in the tree

| Need | What covers it today |
|---|---|
| A list of every command and its key | `IRPrefab::HelpOverlay` (`engine/prefabs/irreden/render/help_overlay.hpp`): a panel generated from the command registry, toggled by F1 by default |
| Frame statistics | `IRPrefab::PerfHud` (`perf_hud.hpp`), F3 |
| Viewer-tunable values | `IRPrefab::Settings::register{Bool,Enum,Float}` (`engine/prefabs/irreden/common/settings_registry.hpp`, Lua `IRSettings`) and the settings menu on Escape |
| Rebinding and searching actions | The Actions window, `Widget::bindAction`, keycap badges while Alt is held ([`command-actions-keymap.md`](command-actions-keymap.md)) |
| Knowing what the cursor is over | The GUI hover-state singleton (`component_gui_hover_state.hpp`) and entity hover detection (`system_entity_hover_detect.hpp`) |
| A consistent look | The widget theme singleton (`component_widget_theme.hpp`) |
| Readable sentences on screen | Native screen text, config key `gui_font = "builtin"` ([`native-text.md`](native-text.md)) |
| A name and a description per creation | `creation.json`, required by the manifest lint and shown by the launcher ([`engine-launcher.md`](engine-launcher.md)) |

### Adoption is thin and inconsistent

- Six of the 33 tracked demos and editors adopt the help overlay, on four
  different keys:
  F1 (`shape_debug`), G (`random_voxels`), backtick (`default`,
  `modifier_demo`, `font_maker`), and F1 plus backtick (`voxel_editor`).
- One creation (`shape_debug`) adopts the settings menu.
- Four creations register no keyboard suite at all, so Escape does nothing
  in them.
- No demo carries a README. The catalog description is the only prose a
  demo has, and it is visible only in the launcher.

### Missing from the engine

1. **In-window identity.** The help panel prints only the heading
   `COMMANDS`. The OS window title is one fixed string for every creation,
   with no setter. A running demo cannot read its own `creation.json`,
   because the file is not staged beside the executable.
2. **Hover help.** No tooltip or hover-description facility exists in the
   engine. The only one in the tree is private to the voxel editor.
3. **A complete control listing.** The help panel lists named commands bound
   to a key press. Mouse gestures (pan, orbit, scroll zoom), polled keys and
   unnamed bindings never appear.
4. **Tier metadata.** Every demo is `kind: "demo"`, so the launcher lists a
   blend oracle beside the lighting showcase with nothing to tell them
   apart.

## Tiers

Each target declares a tier in `creation.json`. The tier describes the
target launched with no arguments.

| Tier | Meaning | Bound by |
|---|---|---|
| `showcase` | Launched by a person to see an engine capability | R1–R10 and R13 |
| `example` | Launched by a person to learn how to build a game mechanic | R1–R11 and R13 |
| `fixture` | Launched by a harness; a person rarely needs it | R1 and R12 only |

The two editors and the launcher are tools, not demos, and `tool` is the
fourth value the key takes. R2–R5, R8 and R13 apply to a tool; the editors
already exceed the rest.

Proposed assignment, which the manifests child applies and the owner can
change by editing a manifest:

| Tier | Creations |
|---|---|
| `showcase` | `default`, `random_voxels`, `day_cycle`, `gpu_particles`, `stateless_particles`, `skeletal_demo`, `audio_playback`, `sprite_demo`, `ui_widgets`, `ui_dockspace`, `lua_widgets`, `shape_debug`, eleven of the `lighting` targets, two of the `z_yaw_rotation` targets |
| `example` | `collision_overlap_demo`, `modifier_demo`, `fog_demo` |
| `fixture` | `analytic_oracle`, `canvas_stress`, `chunk_streaming_smoke`, `detached_probe`, `ir_voxel_yaw`, `lowres_pan`, `lua_perf_grid`, `lua_pipeline_demo`, `metal_clear_test`, `perf_grid`, `persist_roundtrip`, `reposition_stress`, `run_verdict`, `scene_reset`, six of the `lighting` targets, one of the `z_yaw_rotation` targets |
| `tool` | `voxel_editor`, `font_maker`, the launcher |

## Rules

**R1. Tier is declared.** `creation.json` carries `tier` at the top level
and may override it per target. *Check: manifest lint.*

**R2. Identity has one source.** The title is the target's `display`. The
"what this shows" paragraph is the target's `description`, falling back to
the creation's. The paragraph is 80 to 400 characters of plain language:
what is on screen, which capability it shows, one thing to try. The manifest
is staged beside the executable and the window reads it. The OS window
title, the About block of the help panel, the idle text of the help strip
and the launcher's details panel all show these same strings. No second copy
lives in code. *Check: lint on length; a GUI probe compares the About text
with the manifest.*

**R3. One help panel on one key.** F1 toggles the engine help panel, and
backtick is a built-in alias for it. The panel's layout is fixed: About
(title and paragraph), Commands (generated from the command registry), Mouse
(generated from the camera drag table and scroll zoom), Code (R9). The panel
starts closed. A creation never draws its own key legend. In a scripted run
(`--auto-screenshot`, `--auto-record`, `--auto-profile`) both the panel and
the strip start hidden and stay hidden, unless a GUI-test session asks for
them: a scripted F1 or backtick opens the panel as a viewer's would, and a
presentation-suite call turns the strip on. The run flag cannot make that
distinction, because a GUI test is itself an `--auto-screenshot` run.
*Check: lint for suite adoption and for a non-default help key; the R10
probe asserts that both are hidden before it asks for either.*

**R4. Every control is listed.** A key the creation reacts to is a named
command with a description, so the panel lists it. No user-facing polled
keys, no unnamed bindings, no control documented only in a log line or a
README. Hover text never spells a key: the key comes from the binding, so a
rebind cannot make the text wrong. *Check: lint counts unnamed bindings and
polled keys per creation, shrink-only.*

**R5. Hover help.** Every interactive widget carries one sentence saying
what it does. Every kind of scene object the description mentions is
pickable and names itself. The sentence appears in the help strip, one line
at the bottom left. With nothing hovered the strip shows the title and the
help key. A creation with nothing to point at, such as a particle demo,
meets this with a described settings row of its own (R6). *Check: lint (a
help call or a described settings row); the R10 probe hovers one widget,
entity or settings row and reads the strip.*

**R6. Tunables live in the settings menu.** A value the viewer is meant to
change is a settings-registry row with a one-line description. Escape opens
the menu, which holds a Quit button. No such value is reachable only through
a command-line flag. *Check: lint (suite option adopted); review.*

**R7. A plain launch shows the capability.** With no arguments the demo
opens on its most representative scene, moving or reacting, with an authored
camera pose that frames the subject. It never waits silently, never runs out
into an empty window, and never records or saves by itself. *Check: the
`default_view` reference (R10) is taken from the plain-launch pose with no
creation flags.*

**R8. Visual defaults.** Overlay and widget text use the built-in native
face (`gui_font = "builtin"`, 12 px body, 16 px title), set in the
creation's config. Lettering that is part of the picture uses voxel or
lattice text. The default widget theme supplies every chrome colour. The
help panel uses the top left, the F3 frame-rate HUD uses the bottom right,
and the help strip uses the bottom left. Showcases and examples never draw
raw counter rows. Keep developer shorthand such as task IDs and phase names
off screen. *Check: lint for the config keys and for shorthand patterns in
string literals.*

**R9. Code pointer.** `creation.json` carries `source`: one to three entries
of `{path, note}` naming the file to read first and the engine header that
implements the capability. The help panel and the launcher both list them,
and the launcher opens them in the configured editor. *Check: lint resolves
each path against tracked files.*

**R10. Evidence.** The target has a render-verify shot named `default_view`,
or a structural assertion where the scene is not deterministic under the
fixed capture step. It also has a GUI-verify probe of the help surface: the
panel and the strip start hidden (R3), F1 opens the panel, the About text
matches the manifest, every registered command has a row, and, once the
probe has turned the strip on, its text changes on hover. The probe is the
engine's own, run through one engine argument, so no creation carries a
probe table. *Check: lint for the shot and the probe; the harnesses run
them.*

**R11. An example is playable.** The mechanic responds to the viewer's input
on a plain launch, and the first `source` entry is the file a game author
would copy from.

**R12. A fixture says what it proves.** Its description names what it
verifies and which harness runs it. It shows no overlay by default and keeps
Escape as close. The launcher lists fixtures in the `perf` group by default.
Other fixtures appear when Fixtures is on or a typed filter matches them.

**R13. Help text is terse.** A line of on-screen help is a label, then the
fact. This covers hover lines, command and settings descriptions, panel
legends and empty-state hints, and it is the default for every creation, not
only tracked demos.

- One fact per line or sentence. No lead-in, no "you can", no restating the
  control's own name.
- Cut words, never facts: units, ranges and limits stay.
- A key is named with its control: beside it or in its hover line, read from
  the binding (R4), never typed into a sentence. Help text never gathers
  keys into a paragraph or list of their own.
- Text reads whole at every text scale (`gui_text_scale`). A line that does
  not fit is replaced by a shorter whole sentence or left off, never cut
  mid-sentence.
- Colour may carry a line's role (heading, label, live value, key, hint), so
  the words do not have to.

| Instead of | Write |
|---|---|
| If you hold this button down, the preview will keep stepping one frame at a time. | Hold: step one frame. |
| Use this slider to set the size of the brush. | Radius: 1 to 32 voxels. |
| Press G to toggle the grid overlay on and off. | Show or hide the grid. |
| Green rows are loaded, grey rows are still waiting to be lo | Green: loaded. Grey: waiting. |

*Check: review. Wording is a judgment, so no lint grades it.*

## Engine facilities

Each row is new work. Paths in the last column are the existing files it
extends; new headers sit beside them.

| Facility | Shape | Extends |
|---|---|---|
| Manifest keys | Additive `tier` and `source` on `creation.json` version 1 (unknown keys are already ignored) | `engine/asset/include/irreden/asset/creation_manifest.hpp`, `engine/catalog/`, `scripts/lint_creation_manifests.py` |
| Identity | `irreden_bundle_assets` stages `creation.json` beside the executable; a reader picks the target row by executable name; a window-title setter | `cmake/ir_functions.cmake`, `engine/window/src/ir_glfw_window.cpp` |
| Help panel sections | About and Code blocks, and a Mouse section generated from the drag-binding table, then the rows a creation publishes for gestures it reads itself (`HelpOverlay::setMouseRows`) | `help_overlay.hpp`, `help_overlay_layout.hpp`, `camera_gesture.hpp` |
| Presentation suite | One stage table composed like the present suite: help panel, perf HUD, help strip, optional settings menu, with one command-registration call and one "is this an interactive run" predicate, which decides whether the strip draws; one call lets a GUI-test session turn the strip on | `pipeline_suite_registry.hpp` |
| Hover help | A component carrying one sentence, on a widget or a pickable entity; a prefab namespace to set it and to set the idle text; one frame system that reads the GUI hover state first, then the hovered entity, and draws the strip; Lua `IRGui.setHelp(id, text)`; a widget bound to an action takes the action's description | `engine/system/include/irreden/system/ir_system_types.hpp`, `engine/script/include/irreden/script/lua_widget_bindings.hpp` |
| Setting descriptions | An additive description on each settings row, published as that row's hover help | `engine/prefabs/irreden/common/settings_registry.hpp`, `IRSettings` |

The hover-help design is the voxel editor's private one promoted: a
widget-to-text map, the most specific hovered target wins, and a fallback
line when nothing is hovered. The editor moves onto the engine facility once
its entry file has been split.

## Enforcement

A lint, `lint_demo_presentation.py`, follows `scripts/lint_creation_args.py`:
a baseline file records, per target, the rule ids it does not yet meet. The
baseline only shrinks. A pull request is checked against its base, the
master-side job tightens the baseline, and the lint is registered in
`scripts/ratchet_registry.py` and indexed in
[`docs/agents/VALIDATION.md`](../agents/VALIDATION.md). A target that newly
declares `showcase` or `example` cannot enter the baseline: it meets the
rules on arrival. The `create-creation` scaffold emits a compliant creation.

## Decisions

Taken by the owner on 2026-12-23:

1. **Help surface: a one-line help strip plus the F1 panel.** The strip is
   always present in interactive runs; the panel starts closed; backtick is
   an alias, because F1 needs the Fn key on a Mac laptop keyboard.
   *Rejected:* a panel open at launch with tooltips beside the cursor (the
   open panel covers widgets in the three GUI demos, and tooltips need
   placement and delay logic); tooltips only (a viewer has to guess that F1
   exists).
2. **Escape opens the settings menu in showcases and examples**, with Quit
   as a button inside it. Fixtures keep Escape as close. *Rejected:* Escape
   quits and settings open on another key (one more key to teach); a
   settings menu only where a demo has tunables (Escape would mean two
   things across the suite).
3. **Showcase chrome uses the built-in native face at 12 px.** The engine
   default stays the lattice font, as [`native-text.md`](native-text.md)
   decided. *Rejected:* staying on the lattice font (a paragraph in an
   uppercase-only face reads badly); choosing per demo (no consistent look).
4. **Existing C++ demos stay C++ and are polished in place. New mechanic
   examples are written in Lua, as a follow-on epic**, starting with three:
   pick and inspect, a steering swarm, and scene flow (title, play, pause).
   No directories are merged: twins are cross-linked in their descriptions
   and only dead files are deleted. *Rejected:* requiring every showcase to
   be Lua (a rewrite of about a dozen demos); merging the eleven lighting
   showcases into one executable with a scene dropdown (large, and it
   depends on the named-scene question `creation-harness.md` leaves open).

The owner also set the direction for the adoption work in the same session:
fewer arguments at launch, and a demo a viewer can change while it runs. R6
and R7 carry it. Where an adoption child can replace a command-line flag with
a settings row or an in-window control, it does.

Taken by the architect as the design's defaults. They were not put to the
owner in the interview; merging this document accepts them, and review can
strike either:

5. **Descriptions live only in `creation.json`**, staged beside the
   executable and read at startup. C++ and Lua creations are identical, and
   no per-creation code is added. *Rejected:* a header generated from the
   manifest at build time (a generator and an include per creation);
   authoring the text in code with a lint that it equals the manifest (two
   copies to keep in step).
6. **Tiers are a new `tier` key with a per-target override**, and the
   launcher gets a fixtures filter that is off by default and shows the
   hidden count. Fixtures in the `perf` group stay visible with their tier
   badges and are excluded from the hidden count. *Rejected:* reusing
   `kind: "test"` (it is per creation, so
   `lighting` and `z_yaw_rotation` could not split their targets); declaring
   tiers but hiding nothing (the default list stays 49 targets long).

## Rollout

1. **Shared facilities**, one pull request each: manifest keys and the
   manifest half of the lint; identity; the presentation suite; hover help;
   setting descriptions; the evidence half of the lint with a shared GUI
   probe helper; the launcher's tier badge and fixtures filter.
2. **Adoption**, one creation directory per pull request, in parallel. Each
   adoption child edits the pipeline-registration function that the
   stage-suite adoption also moves, so it follows that file's suite child.
   The children for `shape_debug`, `fog_demo` and `voxel_editor` follow the
   entry-file split of those creations.
3. **Tightening**: the baseline is emptied for both tiers, suite adoption
   becomes a hard check, and the scaffold is updated.

`perf_grid` and `lua_perf_grid` are fixtures and are not touched, so the
perf gate is unaffected. Adoption adds no command-line flags to any creation,
and removes the ones a settings row replaces.

### Defects the survey found

Each is fixed by the adoption child for its creation:

- `shape_debug` binds F9 twice: the capture suite's record toggle and an
  unnamed pivot toggle.
- `default` waits silently for a key press and then starts recording.
- `default/main.cpp` is not compiled.
- `collision_overlap_demo`, `lua_pipeline_demo`, `audio_playback` and
  `analytic_oracle` register no keyboard suite.
- `gpu_particles` seeds once with a fixed lifetime, so a plain launch runs
  out of particles.
- `z_yaw_rotation` and `ir_voxel_yaw` hide their feature, or its
  explanation, on a plain launch.

### Capabilities with no demo

Candidates for the follow-on epic of decision 4, beyond its first three:
platformer physics (gravity, spring platforms, move-to), gamepad input, a
glitch and post-effects gallery, a text gallery (voxel, lattice and native),
save slots, a music-driven scene, a walkable streamed world, and gizmos and
undo outside the editor.

## Not in this standard

- A demo framework, a shared `main`, or a named-scene registry.
- Renaming or merging targets.
- Per-demo READMEs. The manifest description and the `source` pointers are
  the documentation; a README would be a second copy.
- Localisation of the on-screen text.
