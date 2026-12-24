# Rotation picking: OpenGL host reading

The OpenGL runtime verification #4865 asks for, covering the rotation picking
that #4864 implemented and #4894 accepted on Metal.

**Result:** every criterion passes except one. The VoxelEditor session
`part_gizmo_reach` fails intermittently in the default spatial view, because a
press on a gizmo handle is sometimes lost (#6249). Rotation picking itself is
clean on OpenGL.

- **Code under test:** unmodified master `453f86d1a`. Every run is therefore
  its own same-session master control.
- **Host:** Windows 10 Pro 10.0.19045, MSYS2 mingw64, `windows-debug` (Debug),
  NVIDIA GeForce RTX 3060 Ti, OpenGL.
- **Date:** 2026-12-23.

[results.json](results.json) holds each arm's exact command, exit code and
verdict lines. [collect.py](collect.py.txt) wrote it from the run logs.

## Summary

The November column is the first run of the same arms, on 2026-11-19 at master
`eea79792d`. Its record is commit `4ad3aed4d` (PR #5224), which merged into a
parent branch after that branch had landed and so never reached master.

| Criterion | November | This run | Verdict |
|---|---|---|---|
| Build ShapeDebug, CanvasStress, VoxelEditor, IrredenEngineTest | exit 0 | exit 0 | met |
| Native suite, clean exit | 3 failed, exit 1 | 4,817 passed, 26 skipped, 0 failed, exit 0 | met |
| Rotation GUI | 8/8 | 8/8 | met |
| Sweep | 360/360 | 360/360 | met |
| Cube | 140/288 | 288/288 | met |
| Tie, three runs | identical, pass | identical, pass | met |
| ShapeDebug default GUI session | 48/49 | 73/73 | met |
| ShapeDebug continuous-zoom GUI session | 5/5 | 5/5 | met |
| CanvasStress `hover_canary` | 1/1 | 1/1 | met |
| VoxelEditor default session | 51/51 | 52/52 | met |
| VoxelEditor `part_gizmo_reach` | 14/24, twice | 18/24, then 24/24 twice | **not met: #6249** |
| render-verify ShapeDebug, no re-bless | 103 of 103 | 104 of 108; one pass exits 2 by design | met, one inherited difference |
| render-verify CanvasStress, no re-bless | 31 of 31 | 31 of 31 | met |
| `light-verify --if-changed` | not required | not required | met |

#5226, #5228, #5989, #5992 and #5995 fixed the November failures.

## Native suite

The picking coverage the criterion names ran and passed:

- `PositionUploadTest.OverflowSortHandlesFirstPopulationAndCountTransitions`
- `OverflowSortBoundTest.UsesAdmittedVoxelSlotsAndClampsToLiveCountAndCapacity`
- `PositionUploadTest.FramebufferEntityIdsAllocateLazilyAndClearIndependently`

## Tie tallies

All three runs read `frames=15372 hits=15372 misses=0 result=PASS` with these
counts, which also equal November's:

| Yaw | Nearer (A) | Farther (Bmin) | Background |
|---:|---:|---:|---:|
| 20 | 2018 | 1259 | 566 |
| 70 | 1908 | 1288 | 647 |
| 160 | 1900 | 1289 | 654 |
| 250 | 1894 | 1254 | 695 |

Both owners appear at every yaw. With no misses, no read fell outside
{0, A, Bmin}.

## The lost gizmo press (#6249)

In the failing run the first Z press on the turned copy starts no drag, and
the five assertions that follow from it fail too. Further runs used a
temporary, uncommitted probe that logged both pick reads at each press:

| Build | Runs | Failing |
|---|---:|---:|
| Unmodified | 3 | 1 |
| With a log-only probe | 22 | 2 |

`GIZMO_HOVER` and `GIZMO_DRAG` each read the pick in the same tick. A frame can
complete between the two reads. The probe caught that at a lost press:

```
hoverPick[frame=33 entity=0   px=278,664 stale=true]
dragPick [frame=34 entity=580 px=796,416 stale=false]
```

`GIZMO_DRAG` sees a current pick, so it sends no event-pixel query. It then
selects the handle by the hover flag, which still describes frame 33. The pick
was right (entity 580 is the X arrow) and the press was dropped.

The session's grab points are not at fault: each press pixel selects the
intended arrow whenever the press is kept. `--legacy-view` read 24/24 in its
one run.

## Image acceptance

Neither target was re-blessed.

- **ShapeDebug:** 104 of 108 checks pass. The four failures are one row,
  `zoom4_yaw270`, in the default pass and in three passes that compare against
  the same reference with an effect registered but off. All four read 99.9245 %
  match, max Δ 105, 52.37 dB. The difference image is limited to sun-shadow
  edges on a few shapes. #5238 already lists this row as moved by #5223, reads
  99.9247 % and 105 for the same move on Metal, and owns the re-bless. This run
  did not build #5223's parent, so the attribution is #5238's to confirm.
- **The `RESULT=CRASH` line in `rv_sd` is a passing check.** The
  `scene_flag_conflict` pass gives the demo two scene flags and requires it to
  refuse them. The ShapeDebug manifest sets `expected_exit: 2` and the message
  the demo must print. `ir-run` reports any non-zero exit as `CRASH`; here it
  read `exit=2 signal=none`, so the program exited by itself. A wrong exit code
  or a missing message would print a `FAIL` row. The only four `FAIL` rows are
  `zoom4_yaw270`, so this pass is one of the 104. Every other ShapeDebug pass
  ended `RESULT=CLEAN`.
- **CanvasStress:** all 31 checks pass.
- 87 ShapeDebug and 28 CanvasStress rows are skipped because no `windows-debug`
  reference is committed for them.

## Kept frames

`frames/` holds the eight `--rotation-pick-test gui` captures (1280×720), named
by shot, from a second 8/8 run. The rotated fixture voxel sits under the
injected cursor, and each rotation is followed by its cardinal.
