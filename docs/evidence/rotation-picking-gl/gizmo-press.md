# Gizmo presses on OpenGL after the #6249 fix

This closes the one criterion [README.md](README.md) records as not met: the
VoxelEditor session `part_gizmo_reach`. Every other reading there stands.

**Result:** the session passes in every run with the fix, 36 of 36. Before the
fix it failed in 3 of 25.

- **Code under test:** `70eae9de9`, the #6249 fix (PR #6255) on master
  `b8614d919`.
- **Host:** the README's host and preset (Windows 10, RTX 3060 Ti, OpenGL,
  `windows-debug`).
- **Date:** 2026-12-23.

[gizmo-press.json](gizmo-press.json) holds the commands and each run's result.
Every run ended `RESULT=CLEAN exit=0`.

| Session | Runs | Result |
|---|---:|---|
| `part_gizmo_reach`, runs made for #6249 | 30 | 24/24 each |
| `part_gizmo_reach`, fresh build of the commit | 6 | 24/24 each |
| `part_gizmo_reach --legacy-view`, fresh build | 1 | 24/24 |
| VoxelEditor default session, fresh build | 1 | 52/52 |

The 30 runs were made just before the fix was committed, from a working tree
whose diff is identical to the commit.

At the old failure rate, 36 clean runs in a row would happen by chance about 1 %
of the time.

The fix changes what happens when the pick is already current at the press. Such
a press sends no event-pixel query, so a run with one reports 3 requests instead
of 4. That happened in 14 of the 36 runs, and each of those presses started its
drag. The runs do not show how many of them had a frame complete between the
hover read and the drag read, which is what used to lose the press. The
`GizmoCurrentPressTest` cases in `test/render/gizmo_drag_reset_test.cpp` cover
that directly.

## Why the other readings still apply

The README's readings are from master `453f86d1a`. Between that commit and
`70eae9de9` no shader, OpenGL backend source or picking code changed apart from
the gizmo fix. The other engine changes are a Metal frame-pacing change and the
removal of unused voxel-pool forwarders. The other arms were not run again.
