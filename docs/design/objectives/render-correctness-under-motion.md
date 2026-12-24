# Objective: rendering stays correct and temporally stable under motion

**Status:** active

## Outcome
Camera motion (yaw / zoom / pan) and entity rotation produce artifact-free,
temporally stable output, and every stability claim is machine-gated — a
regression in crawl, cull, or rotation correctness fails a harness, not an
eyeball.

## Done means
- [ ] All 8 SDF shapes pass the jitter gate (`MAX_JITTER=4.0`) in
  `shape-rotate-jitter-sweep` on `origin/master` — today 2/8 fail on the SDF
  path: the curved-SDF depth-band family (curved_panel 14.25, ellipsoid 7.90 —
  #1920).
- [x] The voxel-path per-shape jitter table is gated (captured 2026-10-27 in
  `docs/design/jitter-validation-harness.md`, all 8 passing).
- [ ] An OpenGL/Linux jitter baseline exists and the gate runs on both
  backends, not only Metal/macOS.
- [x] Picking works during rotation — the per-axis scatter path writes the
  hovered-id SSBO (`docs/design/per-axis-trixel-canvas-rotation.md`).
- [x] Per-axis rotating voxels cast into the shared sun map again without
  the self-occlusion artifact (#1435); scatter-quad conservative-coverage
  waffle resolved (#1494).
- [x] Cull-freeze validation stays green: yaw-time culling never drops
  on-screen content (`IRShapeDebug --cull-validate`) — macOS/Metal on
  2026-10-27: two consecutive 12/12 PASS runs, with all five state-guard arms
  PASS.

## Non-goals
Frame-rate / perf targets (tracked by the perf gate, not this objective);
LOD strategy; new projection modes.

## Current state
The measurement culture is in place:
`docs/design/jitter-validation-harness.md` with
`scripts/dev/shape-rotate-jitter-sweep` and `scripts/render-jitter-metric.py`
pins temporal second-difference under a 1°/step 360° sweep (the metric is
unit-tested in CI); `scripts/cull-verify.py` proves yaw culling against a
frozen wide viewport and asserts the freeze itself; `render-verify` /
`light-verify` gate stills. Checked against master `f980aa72e` on 2026-12-23
from the tree and merged records. No sweep or GUI session was run for this
update, so each measured figure below is its last recorded value.

- Jitter, row 1: unchanged since the 2026-10-27 baseline (macOS / Metal,
  `ee85797c0`; `jitter-validation-harness.md` § Baseline). The SDF path reads
  box 0.69, sphere 0.42, cylinder 0.31, cone 0.11, torus 0.23 and wedge 3.73
  PASS, ellipsoid 7.90 and curved_panel 14.25 FAIL (gate 4.0). #1920 and #1973
  are closed not-planned. On 2026-12-24 the owner kept the row as written and
  reopened the curved-shape work as #6515, which starts by re-measuring both
  rows. Row 1 stays open.
- Jitter, row 2: the voxel rows are part of the standing gate since PR #4862
  (#4821). Three `RENDER=voxel` runs of all eight shapes read a spread of 0
  (tightest: sphere 3.78, headroom 0.22), and under `RENDER=both` or
  `RENDER=voxel` a voxel row over `MAX_JITTER` fails the sweep; the control
  `MAX_JITTER=0.5` on sphere and torus exits non-zero. The sweep defaults to
  `RENDER=sdf` and runs on a host, not in CI. Row 2 verifies.
- Row 3: no OpenGL or Linux jitter baseline exists. The harness doc lists it
  as a follow-up for both sweeps, and no issue is open for it.
- Picking, row 4: PR #4864 (#4820) stages rotation picking on depth-tested
  ownership (`per-axis-trixel-canvas-rotation.md` § Picking follows the
  depth-tested owner). It is accepted on Metal (PR #4894) and read on OpenGL
  (`docs/evidence/rotation-picking-gl/README.md`, PR #6250, master
  `453f86d1a`, Windows): rotation GUI 8/8, sweep 360/360, cube 288/288, the
  tie pass identical over three runs. Row 4 verifies. #4865 stays open for one
  editor criterion, the `part_gizmo_reach` session losing a gizmo press on
  OpenGL (#6249).
- Row 5 verifies as before: the per-axis sun-shadow resolve (PR #1453) and the
  waffle fix (PR #1523), superseded by PR #3980's exact finite-face scatter.
- Cull, row 6: last recorded green on 2026-10-27 (PR #4784: two consecutive
  12/12 PASS runs with all five state-guard arms PASS).
- canvas_stress: `canvas-stress-rotate-jitter-sweep` last read 1.44 on
  2026-10-27 (the June baseline read 1.19).
- Lighting under yaw: epic #4961 closed on 2026-12-19 with 18 children: one
  sun-shadow receiver model across camera yaws (PRs #5119, #5202), a
  world-stable cascade lattice (PR #5223) and deterministic sun-record
  admission (PR #5063), each with a gate that fails on its parent. Open: #6325
  (contact ambient occlusion changes for one frame at a cardinal crossing) and
  #6247 (face colours swap at shape edges in five `IRFogDemo` rows on OpenGL).

## Progress ledger
| Date | Epic / issue | Delta |
|---|---|---|
| 2026-06-02 | #1435 / PR #1453 | per-axis sun-shadow resolve under camera Z-yaw |
| 2026-06-05 | #1494 / PR #1523 | conservative-coverage waffle fix; its dilation mechanism was superseded by PR #3980's exact finite-face scatter on 2026-10-01 |
| 2026-06-21 | #1883 / PRs #1907, #1917; #1922 / PR #1928 | seam crawl fixed and corner spikes routed to epic #1933; the jitter harness and its 4/8 SDF baseline |
| 2026-06-23 | #1920; #1954 / PR #1972 | curved-SDF shimmer closed not-planned (routed to #1973, also closed not-planned on 2026-06-29); canvas_stress baseline 1.19 |
| 2026-07-20 | — | objective seeded |
| 2026-09-13 | PRs #3210, #3349 | cull-verify relative-only contract and freeze guard; last green native run (12/12) before the 2026-10-27 red |
| 2026-10-27 | sweep; #4780, #4781 | re-verified against master `ee85797c0`; jitter re-measured with the pivot pinned (SDF 6/8, voxel 8/8), cull-verify red, canvas_stress 1.44; row 5 ticked; the harness pivot defect and the cull red filed |
| 2026-10-27 | #4780 / PR #4784 | cull-validation pose parity restored; two consecutive 12/12 PASS runs. Row 6 verifies. |
| 2026-10-27 | #4781 / PR #4785 | `shape-rotate-jitter-sweep` pins `--pivot-origin`; the harness-doc baseline table is re-measured on both render paths (14 of 16 pass) |
| 2026-11-02 | #4821 / PR #4862 | voxel jitter rows join the standing gate after a three-run capture with zero spread on all eight shapes; under `RENDER=both` a voxel row over `MAX_JITTER` fails the sweep. Row 2 verifies. |
| 2026-11-02 | #4820 / PRs #4864, #4894 | rotation picking staged on depth-tested ownership; Metal acceptance recorded 2026-11-05 |
| 2026-12-19 | #4961 | epic closed, 18 children: lighting stable under camera yaw (one sun-shadow receiver model, stable cascade lattice, deterministic sun-record admission) |
| 2026-12-23 | #4865 / PR #6250 | rotation picking read on OpenGL (Windows, master `453f86d1a`): rotation GUI 8/8, sweep 360/360, cube 288/288, tie pass identical over three runs. Row 4 verifies; #4865 stays open for the editor's `part_gizmo_reach` session (#6249) |
| 2026-12-23 | sweep | re-checked against master `f980aa72e` from the tree and merged records, no harness run; rows 2 and 4 ticked; row 1 unchanged (SDF 6/8, the curved-SDF family unowned); row 3 has no baseline and no issue |
| 2026-12-24 | owner decision; #6515 | row 1 stays as written (all eight SDF shapes); the curved-SDF jitter work for ellipsoid and curved_panel is reopened as #6515 |
