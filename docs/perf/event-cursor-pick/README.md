# Event-cursor pick evidence

This directory records the functional and performance qualification for event-cursor picking.
The selected implementation keeps the normal 32-byte hover record and performs a completion-gated
GPU re-query only when the INPUT cursor differs from the rendered cursor. The rejected predecessor
retained a 32-byte record for every framebuffer pixel. The mechanism and completion contract are
described in [the pick contract](../../design/pick-frame-contract.md).

## Pinned merge-pair qualification — 2026-12-14

[The paired record](merge-pair-2026-12-14/README.md) qualifies the final
implementation at parent `69a990038` and head `75d9d3e2e`, as required by
issue #5002's A6 correction. Both independent Release trees use default Metal
frame overlap on the same M4 Max host. The latency and million-scene cost
gates pass; all six render suites pass, and all 281 paired frame rows plus
the nine-yaw capture pairs have maximum parent/head delta 0. The record keeps
the raw attempts, fixed bounds, excluded contaminated pair, hashes and images.
It completes criteria 4, 5 and 8 while retaining the functional record below.

## Native Metal requalification — 2026-12-13

[The functional record](qualification-2026-12-13.txt) tests
`c31d419da32e2b89b1f2daabe52e1cc1a1d4a208`, after the final scatter replay
implementation merged in [PR #5135](https://github.com/jakildev/IrredenEngine/pull/5135).
These runs used Apple M4 Max, macOS, Debug, offscreen Metal and default frame overlap.
Recorded by Codex (GPT-6).

| Check | Observed |
|---|---|
| ShapeDebug GUI | 70/70; cardinal and rotated click/hover target B, zero stale-input ticks |
| Highlighted foreground and empty-background queries | Both select the asserted owner with `stale=false` |
| Previous-frame fault | Expected failure: 64/70, including both newest-frame checks |
| Rotation owner | 8/8 |
| Native pick/readback/priority/hover tests | 20/20 |
| Legacy editor | `face_pick` 14/14; `part_gizmo_reach` 24/24 |
| Default editor | `face_pick` 14/14; rendered-texel agreement 83/83 and 708/708 |
| Detached hitbox | 1/1; hovered=442, expected=442 |
| Request-to-dispatch sample | ShapeDebug logged 8.383 ms; one sample, not a latency distribution |
| Shader parity and scatter controls | Audit clean; six scatter visibility tests pass |

This functional record is retained by A6 on
[issue #5002](https://github.com/jakildev/IrredenEngine/issues/5002).
The [pinned merge-pair record](merge-pair-2026-12-14/README.md) supplies the
completed Release timing and pixel checks. The interrupted build and partial
captures described in the earlier transcript are not graded as completed checks.

## Historical qualification

The results below and in [performance.txt](performance.txt) belong to earlier
revisions. In particular, the 2026-12-11 timing head `5e6794a13` predates the
final scatter replay and does not qualify that implementation's cost.

Historical record authored with Codex (GPT-5), on Apple M4 Max, macOS, Metal,
Debug unless a row states Release.
The overlap-default parent renderer is `72cab9d97cd4d3a605c05d962c8c2bb8966ae65c`.

| Check | Parent | Selected re-query head |
|---|---|---|
| Cardinal MOVE A to B + PRESS, same batch | Historical positive control clicks/hovers A and reports stale | Click/hover B (499), frame 155, stale=false, zero stale input ticks |
| Non-cardinal yaw 0.35, same batch | Historical positive control clicks/hovers A and reports stale | Click/hover B (499), frame 194, stale=false, zero stale input ticks |
| ShapeDebug GUI | Not repeated at the overlap-default parent | 60/60 assertions pass |
| Query request-to-dispatch | Not applicable | 8.206–10.056 ms in the GUI run |
| Previous-completed-frame fault | Not repeated on parent | Frame-current assertions fail by construction |
| Rotation owner | Not repeated on parent | 8/8 assertions pass |
| Detached hitbox padding band | Not repeated on parent | 1/1; hovered=439, expected=439 |
| Native `PresentedPick*` | Existing parent suite retained | Focused suite passes |
| Editor legacy controls | Not repeated on parent | `face_pick` 14/14; `part_gizmo_reach` 24/24 |
| Rejected whole-frame Release performance | Five paired controls | Frame +0.292 ms, GPU +0.271 ms, input-to-present +0.290 ms; rejected |
| Selected re-query Release performance | Ten interleaved pairs in each of three baseline scenes | Criterion 4 passes all scenes; million frame +0.045 ms and GPU span +0.005 ms, criterion 5 passes |

[Parent cursor](parent-cursor.txt), [head cursor](head-cursor.txt),
[fault](older-frame-fault.txt), [rotation](rotation.txt),
[parent editor](parent-editor.txt), [head editor](head-editor.txt),
[editor correction matrix](editor-pick-matrix.txt), [performance](performance.txt),
[detached hitbox](detached-hitbox.txt).

The legacy `same_batch_move_press_is_stale` assertion is inverted to
`same_batch_move_press_is_current`. The click callback records the stale flag and owner at dispatch,
and the GUI counter reads the profile report's stale-input counter. The cardinal and rotated
same-batch shots both select B; settled frames cannot hide a stale click.

The final [PR #5135 thread](https://github.com/jakildev/IrredenEngine/pull/5135)
subsequently reports two Windows OpenGL GUI runs at 70/70 on `0c9f7532d`.
Those are the prior author's cross-host results; this requalification ran on Metal.
