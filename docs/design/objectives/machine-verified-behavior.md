# Objective: behavior changes are provable by harness on every supported host

**Status:** active

## Outcome
No reviewer — human or agent — ever takes "it looks right" on faith. Every
behavior-bearing change is demonstrable by a committed harness (render
refs, GUI assertions, perf gate, acceptance evidence), on the hosts the
engine actually ships from.

## Done means
- [ ] render-verify reference sets exist for `linux-debug` and
  `windows-debug` on the covered demos — today refs are essentially
  macOS-only (shape_debug 33 / lighting 51 / fog_demo 13 / canvas_stress
  14 PNGs, vs a single 6-PNG linux set for canvas_stress and zero
  windows refs).
- [ ] gui-verify coverage grows beyond its two participants
  (`voxel_editor`, `lua_widgets`): every interactive creation that ships
  hover/click/pick behavior carries assertions.
- [ ] The CI perf gate covers `IRLuaPerfGrid` beside `IRPerfGrid`; an
  OpenGL-host baseline still needs to exist beside the committed Metal one.
- [x] The acceptance-evidence loop (author table + `review-acceptance`
  grading, shipped 2026-07-20) is observably in force: recently merged
  planned PRs carry graded `## Acceptance evidence` tables.

## Non-goals
Pixel-reference coverage for every demo (structural/analytic oracles like
`analytic_oracle`'s manifest are the preferred form where pixel refs would
be brittle); gating on hosts the fleet doesn't run.

## Current state
Measured against master `f980aa72e` on 2026-12-23. Row 4 verifies; rows 1 and
3 are open on one half each, and row 2 is open again.

Row 1: twenty creations carry render-verify manifests
(`creations/{demos,editors,launcher}/*/test/references/manifest.json`;
`analytic_oracle` is structural-only with zero PNGs), each declaring the
presets it gates through `sweep_backends` (PR #4706). Reference PNGs by
preset: `macos-debug` 382 across 19 creations; `windows-debug` 104 across five
(shape_debug 34, fog_demo 50, canvas_stress 8, lighting 5, perf_grid 7);
`linux-debug` 6, the stale canvas_stress set (#1969 open, needs a GL host; the
perf_grid bless #3544 open). The row stays open on its Linux half.

Row 2: gui-verify has seven participants (voxel_editor, lua_widgets,
shape_debug, canvas_stress, ui_widgets, font_maker and the launcher). Two
interactive creations carry no GUI assertions: `ui_dockspace`
(`IRUIDockspace`: draggable panels and splitters through
`HITBOX_MOUSE_TEST_GUI` and the widget input systems) and `z_yaw_rotation`
(`IRZYawInteractive`: a per-voxel entity pick on click in `main_mouse.cpp`).
Both predate the 2026-10-27 tick, which counted only creations that register
widgets. On 2026-12-24 the owner confirmed the untick, and #6516 was filed for
the assertions; it waits for #6382 and #6388, which rewrite both files. The
row is unticked.

Row 3: the perf gate (`perf-gate.yml`; a mean-frame regression over 10% fails
the PR) measures `IRPerfGrid` and `IRLuaPerfGrid` (PR #4776) on GPU-less
hosted Linux runners, with seven `baseline_latest/linux-x86_64-*` slugs on the
`perf-baseline` branch. No GPU OpenGL or Windows baseline exists (#3814 and
#4155 are open, parked for the owner), so the row stays open on its baseline
half.

Row 4: of the twenty newest merged PRs (#6212 to #6257), fifteen carry an `##
Acceptance evidence` table, eleven of the twelve with a `Closes` line among
them (the exception is PR #6228), and the reviews of PRs #6216 and #6244 grade
each criterion. `test/` holds 503 tracked files across 22 domains, and the
harness scripts' own suites run in `render-harness-tests.yml`.

## Progress ledger
| Date | Epic / issue | Delta |
|---|---|---|
| 2026-07-20 | — | objective seeded |
| 2026-07-31 | PR #2622 | shape_debug joins gui-verify (help overlay, perf HUD, settings menu) |
| 2026-09-06 | PR #3065 | `windows-debug` reference set for shape_debug |
| 2026-09-26 | PR #3834 | `windows-debug` sets for canvas_stress, lighting, fog_demo, perf_grid |
| 2026-10-01 | PR #3993 | canvas_stress `hover_canary` gui-session |
| 2026-10-18 | PRs #4537, #4579 | ui_widgets and font_maker gui assertions |
| 2026-10-19 | #4531 / PR #4600 | launcher gui assertions |
| 2026-10-23 | #4660 / PR #4706 | per-backend `sweep_backends` manifest scope; `render-verify --all` can pass on a GL host |
| 2026-10-27 | sweep; #4766 | re-verified against master `ee85797c0`; rows 2 and 4 ticked; #4766 filed for the perf gate's second surface (row 3) |
| 2026-10-27 | #4769 / PR #4771 | the `gui-verify` skill's participant table lists all seven GuiTest participants (sweep finding) |
| 2026-10-28 | #4766 | perf-gate second-surface half: `IRLuaPerfGrid` added beside `IRPerfGrid`; OpenGL-host baseline remains #3814 |
| 2026-12-23 | sweep | re-verified against master `f980aa72e`: render-verify manifests 12 → 20, `macos-debug` 382 PNGs, `windows-debug` 104, `linux-debug` 6; perf-baseline slugs 6 → 7; `test/` 355 → 503 files. Row 2 unticked: `ui_dockspace` and `z_yaw_rotation` ship click and pick behaviour with no GUI assertions. Rows 1 and 3 stay open (#1969, #3544; #3814, #4155) |
| 2026-12-24 | owner decision; #6516 | the row-2 untick stands; #6516 filed for GUI assertions on `ui_dockspace` and `IRZYawInteractive` |
