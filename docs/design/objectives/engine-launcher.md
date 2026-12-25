# Objective: the launcher is how a human builds, runs, and browses creations

**Status:** achieved

## Outcome
A human on any supported host opens `IRLauncher` and never needs a terminal
to find a creation, read what it demonstrates, build it, run it with a named
preset, see whether the run was clean, open its source in the IDE, or look
at the voxel entities, prefabs and screenshots the engine has produced.

## Done means
- [x] Every tracked creation ships a `creation.json` whose description,
  group and targets the launcher shows; the manifest lint is green in CI.
- [x] Build from the launcher streams the `ir-build` log into the window and
  reports the exit; a broken `build/` never prevents the launcher from
  starting (`ir-launcher` runs the installed copy under `build-launcher/`).
- [x] Run from the launcher hands off through `ir-run`, and the child's
  `RESULT=` verdict is shown on the target row when the launcher resumes.
- [x] Open in IDE opens the creation directory in the configured editor on
  macOS, native Windows, and Linux/WSL.
- [x] A `.vxs` or prefab selected in the asset panel previews live in a
  viewport; a screenshot previews in an image widget.
- [x] The hand check (open, build `shape_debug`, run it, close it, see the
  verdict, open in IDE) is recorded on each of the three hosts, or waived by
  the owner. Waived on 2026-11-05 at the close of epic #4525: the scripted
  launcher sessions and the `ToolSpawn`, `HandOff` and `CatalogScan` tests
  stand in.
- [x] (v2) The launcher catalogs the checkout it was built from plus the
  worktrees configured beside it, shows each creation's root, switches the
  active worktree from a header picker without restarting, and builds and
  runs a worktree's creation in that worktree's own tree; the
  `multi_root` GUI session and the `ToolSpawn` / `CatalogScan` routing rows
  are green.

## Non-goals
Fleet status in the launcher (jobs, PRs, claims); multi-root or worktree
switching in v1 (v2 adds it, limited to the base checkout's immediate
`.claude/worktrees/*`; arbitrary paths and other checkouts stay out); a
package/export button (cross-host-shippability owns it); embedding a running
demo inside the launcher window; renaming existing targets.

## Current state
Design: [`docs/design/engine-launcher.md`](../engine-launcher.md). Checked
against master `f980aa72e` on 2026-12-23. Rows 1–5 and 7 verify; row 6 is
ticked on the owner's waiver (2026-12-24). `scripts/lint_creation_manifests.py` reads 34 of 34
manifests clean and runs in `engine-tests.yml`. The catalog
(`engine/catalog`), the streamed `ir-build` log and the `ir-run --result-file`
hand-off (`creations/launcher/main.lua`,
`creations/launcher/scripts/details.lua`), per-OS Open in IDE
(`engine/world/src/tool_spawn.cpp`), live previews
(`creations/launcher/scripts/assets.lua`), `ir-launcher`
(`engine/tools/bin/ir-launcher`) and worktree roots (PR #4709) are in place
with their tests (`test/catalog/catalog_scan_test.cpp`,
`test/world/tool_spawn_test.cpp`, `test/world/hand_off_test.cpp`,
`scripts/fleet/tests/test_ir_launcher.sh`).
`creations/launcher/session_shots.hpp` holds eleven GUI session tables,
`launcher_main` through `multi_root`, each shot paired with its assertions
since PR #6189. No GUI session was run for this update and CI runs none, so
rows 4 and 7 stay verified by test only.

Row 6: the hand check was never run. Epic #4525 closed on 2026-11-05 with 14
of 14 children merged; its close-out records the check as not run by hand on
any of the three hosts and waived by the owner, with the scripted sessions and
tests standing in. On 2026-12-24 the owner accepted that waiver as meeting the
row, so the row is ticked on the waiver and not on a hand run.

Since the epic: the project browser is built from `IRCatalog.inventory` (PRs
#6071, #6100), targets carry typed launch options from build-time argument
descriptors (PRs #6019, #6075, #6106), text is the native face (PR #5930), the
layout fits at content scale 2 (PR #6107), macOS has a persistent Dock app (PR
#6009), and the Windows launcher pulls updates (PR #6161).

## Progress ledger
| Date | Epic / issue | Delta |
|---|---|---|
| 2026-10-17 | — | objective seeded with the design doc |
| 2026-10-18 | #4525 / #4526 | PR #4535: `creation.json` v1 for every demo and editor; manifest lint in Engine Tests |
| 2026-10-19 | #4525 / #4527, #4528, #4529, #4530 | PRs #4539 (JSON reader, manifest contract), #4542 (catalog scan and build-tree join), #4556 (`spawnTool`, hand-off verdict, `ir-run --result-file`), #4541 (`IRGui.makeImage`) |
| 2026-10-20 | #4525 / #4531, #4532, #4564, #4592, #4595, #4608, #4617, #4637 | PRs #4600 (IRLauncher v1, `ir-launcher`), #4614 (thumbnails, asset browser, live previews), #4609, #4598, #4599, #4633 (editor and open-folder as hand-offs), #4649 (supervisor suite on Windows), #4639 |
| 2026-10-22 | #4675 | v2 Done-means row; worktree roots, the picker and per-root Build / Run (§D7-v2) |
| 2026-10-22 | #4525 / #4601 | PR #4654: `IRLayout` binding, persistent dockspace; steward close-out, 14/14 merged, umbrella parked for the three host reports |
| 2026-10-25 | #4675 / PR #4709 | worktree roots, header picker, per-root actions (§D7-v2); `multi_root` 37/37 on macOS, routing rows green. Row 7 verifies. |
| 2026-10-27 | sweep | re-verified against master `ee85797c0`; rows 1–5 and 7 ticked; row 6 waits on the host reports |
| 2026-10-27 | #4768 / PR #4773 | the manifest lint enumerates the launcher's own manifest beside every tracked CMake creation (sweep finding) |
| 2026-11-05 | #4525 | epic closed, 14/14 children merged; the owner closed it without the per-host hand check, which is recorded as not run and waived. Row 6 stays unticked and has no owner. PR #4915 refreshed the `launcher_main` reference |
| 2026-12-19 | PRs #5930, #6009, #6019, #6071, #6075, #6100, #6106, #6107, #6161 | native text; persistent macOS Dock app; project browser from `IRCatalog.inventory`; typed launch options from build-time argument descriptors; layout fits at content scale 2; Windows update flow |
| 2026-12-23 | sweep | re-verified against master `f980aa72e`: manifest lint 34/34, eleven session tables (shots paired with assertions, PR #6189); rows 1–5 and 7 stay ticked; row 6 open, waived on the epic and not reworded here |
| 2026-12-24 | owner decision | row 6 reworded to admit the owner's waiver of 2026-11-05 and ticked; every row is ticked and the status is `achieved` |
