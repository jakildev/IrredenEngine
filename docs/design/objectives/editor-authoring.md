# Objective: the voxel editor is how the engine's assets actually get made

**Status:** active

## Outcome
`IRVoxelEditor` is the tool real assets are authored with — creating,
editing, saving, and loading voxel entities end-to-end through the UI is
routine, proven by scripted interaction rather than claimed.
The ordinary launch experience must also let an evaluator discover the tools,
predict an edit, recover from a mistake, and reopen the resulting asset without
implementation-specific instructions.

## Done means
- [x] The #766 proof-of-usability lands: five test entities (ant, bird,
  rock, mushroom, tree) authored end-to-end through the editor via
  scripted GUI interaction and saved as `.vxs`.
- [x] The Phase-0 mechanism probes pass: keyboard→command dispatch,
  world→screen mapping accuracy, drag stroke, A/D binding overload
  (`docs/design/editor-authoring-friction.md` §"Phase 0 mechanism probe"
  — run, gate passed).
- [x] The gui_scale space mismatch is reconciled —
  `GuiInputEvent.screenPx_` and `worldToScreen` agree on one space
  (the known ergonomic gap in `editor-authoring-friction.md`).
- [x] The editor participates in the verify culture beyond its current
  22 GUI assertions: assertion coverage grows with each authoring
  feature, and editor scenes get reference images or a structural
  oracle.
- [x] A composite entity — a root plus parts with per-part LOD bands and
  attached components — is authored end to end through the GUI harness from
  a loaded creation module and round-trips through `Prefab.spawn` (#3974).
- [ ] A blank document supports visible floor/work-plane placement, a hover
  preview, continuous sculpting, and an explicit operation/tool choice; an
  evaluator completes the blank-asset task without a seeded fixture or bake.
- [ ] Navigation and editing shortcuts have one visible meaning in their active
  context, and supported durable edits can be undone/redone without changing
  another part or frame. Save feedback describes actual persistence.
- [ ] A part is sculpted in its own local voxel grid while its placement and
  parent-child transforms remain intact. Composition supports independently
  rotating child canvases and round-trips the hierarchy it exposes.
- [ ] An author can preview the supported frame/pose/part motion, reset the
  preview without changing authored data, and save/reopen the advertised state.
- [ ] Each authoring change includes both deterministic regression evidence and
  the applicable task-based usability evidence from
  [gui-verify](../../agents/skills/gui-verify.md#task-based-usability-pass).

## Non-goals
The owner authorized safe animation/runtime preview and local-part hierarchy
authoring on 2026-11-01. A full curve/event timeline, IK/chain solvers,
particles/lights/audio authoring, and multi-window polish from
`docs/design/entity-editor-epic.md` remain separate follow-on scopes. The 2026-05 phase
epics (#606–#613) are retired; a phase revives only as a fresh,
objective-linked decomposition. Adopting dear-imgui — the trixel-rendered UI
is the standing bet.

## Current state
Checked against master `f980aa72e` on 2026-12-23 from the tree and merged
records; no GUI session was run for this update. Rows 1–5 verify as recorded;
rows 6–10 are open.

Validators (`docs/design/editor-validation.md` owns the list): `--gui-session`
names 55 scripted sessions (`drag_probe` through `composite_proof`,
`creations/editors/voxel_editor/sessions.hpp`), the fixture module registers
20 more (`creations/editors/voxel_editor/test/module/init.lua`), and the
committed render-verify set is the `mode_preview_grid` / `mode_preview_revox`
pair (`creations/editors/voxel_editor/test/references/macos-debug/`). PR #6156
moved the session checks out of `main.cpp` (13,086 → 9,611 lines); the file is
still over the 2,000-line budget that epic #6266 enforces under
one-home-per-concept.

Rows 1–5: the five #766 entities (ant, bird in two frames, rock, mushroom,
tree) and `composite_proof` are committed under `assets/voxel/entities/`, and
`IRShapeDebug --load-vxs` / `--load-prefab` play them back. The debug-overlay
`worldToScreen` delegates to `worldPos3DToMouseScreenPx` (PR #4791). The
module paths `author-entity.py` writes are portable (#4753, PR #4789). The
entity-creator epic (#3974) closed on 2026-10-13.

Rows 6–10, the 2026-11-01 authoring rework: the features landed with scripted
sessions. Blank-document sculpting with hover previews and continuous strokes,
hierarchy and transactional saves (PR #4868); a transformed part sculpted in
an isolated local canvas (PR #4869); named documents and save checkpoints (PR
#4872); assembly motion preview that leaves authored poses unchanged (PR
#4876); aligned placement and construction grids (PR #4882); fill, colour
picking and dimensioned shapes on a sized work plane (PRs #4895, #4896); saved
dock layouts, the actions window and persistent keymaps (PRs #4903, #4908);
upright orbit, cursor-anchored zoom and shape erasing (PRs #4940, #4944). The
sessions `sculpt_workflow`, `sculpt_single_save`, `hierarchy_workflow`,
`local_canvas`, `document_workflow`, `motion_preview`, `undo_history`,
`actions_workflow`, `spatial_navigation` and `shapes_workflow` are in the
session table. PRs #4868, #4869, #4872 and #4876 each state that their
scripted evidence is not a source-blind usability pass, and no task-based
usability trace (row 10) is committed or attached to a merged PR. Rows 6–9
therefore have regression evidence only, and stay open with row 10.

Since the rework: native text and panels fitted to its metrics (PRs #5933,
#6033), one consolidated editor state (PR #5544), the pipeline suites adopted
(PR #6067), and gizmo fixes (PRs #5992, #5995). Open: #6249, a gizmo press
lost on OpenGL in `part_gizmo_reach`.

## Progress ledger
| Date | Epic / issue | Delta |
|---|---|---|
| 2026-07-20 | — | objective seeded |
| 2026-09-14 | #766 / PRs #2472, #2558, #2577, #2593, #3151 | five entities authored end to end via scripted GUI sessions; Done-means row 1 verifies |
| 2026-09-14 | `editor-authoring-friction.md` §Phase 0 | mechanism probes run, gate passed; Done-means row 2 verifies |
| 2026-09-19 | #604 close-out; #608/#610/#612/#613 retired; #3148, #3149 approved | phase direction now flows from this objective plus the friction-report review |
| 2026-09-30 | #3974 (proposal), #3982 | friction-report review done; non-goals narrowed to phases 3, 4, 7, 8; composite-entity Done-means row added |
| 2026-10-13 | #3974 / #3992 | composite proof authored through the harness from the fixture module, committed, and spawned by `Prefab.spawn`; Done-means row 5 verifies |
| 2026-10-15 | sweep | Current state re-verified against master `741d3f0ab`; Done-means row 4 verifies (29 sessions plus the `mode_preview` render-verify set); row 3 confirmed open; entity-creator follow-ups recorded; owner's hands-on pass is the next input |
| 2026-10-16 | #4396 / PR #4401 | the bake slider's held radius is what `bakeSphere` models; `test_bake_radius_guard` fixture |
| 2026-10-17 | #4220 / PR #4487; #4420 / PR #4492; #4467 / PR #4468 | panel overlap fixed; gizmo handles take clicks only in a G transform mode (owner decision); `test_radius` re-pinned |
| 2026-10-20 | PR #4640 | `--gui-layout-check` gates the editor shot table |
| 2026-10-23 | #4402 / PR #4694; PR #4689 | COPY YAW bound to sessions (`test_yaw`); shared undo service and the `undo_history` session (30 sessions, 8 fixture) |
| 2026-10-27 | sweep | re-verified against master `ee85797c0`; audit list drained; row 3 reframed (`worldToScreen` is a dead helper); no Part 4 yet |
| 2026-10-29 | #4767 / PR #4791 | debug-overlay `worldToScreen` delegates to `worldPos3DToMouseScreenPx`; dead `screenToWorld` removed; Done-means row 3 verifies |
| 2026-11-01 | owner-directed authoring rework | Added blank-document sculpting, trustworthy editing/persistence, local-part hierarchy, safe motion preview, and task-based usability criteria; existing feature proofs remain complete, the expanded outcome remains open |
| 2026-11-11 | PRs #4868, #4869, #4872, #4876, #4882, #4895, #4896, #4903, #4908, #4940, #4944 | authoring rework features landed between 2026-11-03 and 2026-11-11 with scripted sessions: blank-document sculpting, hierarchy and transactional saves, local-canvas part sculpting, named documents and checkpoints, motion preview, work-plane shapes, actions and keymaps, spatial navigation. Rows 6–10 stay open: no task-based usability evidence |
| 2026-12-23 | sweep | re-verified against master `f980aa72e`: 55 named sessions, 20 fixture-module sessions; module paths portable (#4753, PR #4789, 2026-10-30); `main.cpp` 13,086 → 9,611 lines (PR #6156); rows 1–5 stay ticked, rows 6–10 open |
