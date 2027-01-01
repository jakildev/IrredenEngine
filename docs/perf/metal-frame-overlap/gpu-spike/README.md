# GPU spike: how late Metal's paced starts fall after one long GPU frame

This record measures the stall that one long GPU frame causes on Metal, and the
[GPU sample limit](../../../design/metal-frame-overlap.md#gpu-sample-limit) that
bounds it.

## Result

| Question | Reading | Grade |
|---|---|---|
| Control, limit off: does a 200 ms GPU frame make later paced starts late? | Worst start 15.8–16.7 ms past GPU completion; 11–13 starts per spike more than 0.5 ms late, 77–89 ms in total | Stall present (over 10 ms) |
| Head, limit on: how late is the worst later paced start? | No start fell past GPU completion, over nine spikes in three runs (bound 0.5 ms) | Met |
| Head: is each injected sample marked as limited? | 9 of 9 | Met |
| Head without injection: does the limit act on steady frames? | 0 of 450 steady samples limited | Met |

The estimate two frames after the spike reads 30.9–31.3 ms on the control and
11.3–12.0 ms on the head.

## Limits

- One host, one scene, offscreen. A presented frame can also wait in
  `nextDrawable()`; a GPU spike there is unmeasured.
- The injection is a single long frame. Two or more in a row still stall by
  design (a model, not a measurement, gives 17.3 ms for two).
- A spike before pacing first engages, during startup, is unmeasured.
- With overlap off nothing is paced, so a start has no lateness reading. Those
  arms are compared by wall time in the table below. The wall times of the
  frames after a spike vary by tens of milliseconds between runs of one arm, so
  they are context, not a graded reading.
- The steady cost of the limit against the exact parent (30 interleaved pairs)
  is not part of this record.

## Capture

- Release `IRPerfGrid`, Apple M4 Max, macOS 27.2.1, AC power, offscreen million
  0° scene, 300 frames per run.
- `million-profiling-off-gpu-spike.lua` holds back the GPU work of report rows
  100, 180 and 260 by 200 ms each; the `-blocking` preset adds
  `metal_frame_overlap = false`.
- *control* has the injection and the record fields with the limit off; *head*
  adds the limit. Both were captured from the head checkout, so every manifest
  carries the head's commit: [`binaries.json`](binaries.json) maps each binary to
  its own commit, and [`analyze.py`](analyze.py) checks it.
- [`run_matrix.sh`](run_matrix.sh) ran all eight inside one guarded hold on
  2026-12-29. [`raw/quiet.report`](raw/quiet.report) reads `GUARDED`, and speaks
  for the `unknown` verdict each run records under it.
- An earlier hold the same day ran the same matrix and ended `BREACH`, because
  another session on the host woke during it. That set is discarded whole and
  not counted. It read the same way: 16.2–18.2 ms on the control and no late
  start on the head.

`python3 analyze.py` prints these tables and exits 1 if a graded reading fails.

| Arm | Injected frame | Estimate two frames later (ms) | Worst late start (ms) | Late total over 0.1 ms (ms) | Starts over 0.5 ms late | Sample limited | Injected frame and its join (ms) | Next ten frames (ms) |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| control-overlap | 100 | 31.34 | 16.69 | 79.63 | 11 | 0 | 225.06 | 312.35 |
| control-overlap | 180 | 30.86 | 16.02 | 76.76 | 11 | 0 | 222.34 | 305.77 |
| control-overlap | 260 | 30.88 | 15.76 | 88.55 | 13 | 0 | 225.23 | 262.73 |
| head-overlap-1 | 100 | 11.58 | 0.00 | 0 | 0 | 1 | 221.72 | 156.21 |
| head-overlap-1 | 180 | 11.39 | 0.00 | 0 | 0 | 1 | 224.89 | 151.37 |
| head-overlap-1 | 260 | 11.94 | 0.00 | 0 | 0 | 1 | 225.07 | 145.69 |
| head-overlap-2 | 100 | 11.29 | 0.00 | 0 | 0 | 1 | 225.69 | 115.63 |
| head-overlap-2 | 180 | 11.94 | 0.00 | 0 | 0 | 1 | 225.33 | 157.88 |
| head-overlap-2 | 260 | 11.71 | 0.00 | 0 | 0 | 1 | 221.83 | 144.33 |
| head-overlap-3 | 100 | 11.63 | 0.00 | 0 | 0 | 1 | 224.82 | 151.60 |
| head-overlap-3 | 180 | 11.97 | 0.00 | 0 | 0 | 1 | 225.02 | 115.03 |
| head-overlap-3 | 260 | 11.56 | 0.00 | 0 | 0 | 1 | 225.28 | 154.06 |
| control-blocking | 100 | - | - | - | - | - | 243.11 | 184.70 |
| control-blocking | 180 | - | - | - | - | - | 229.83 | 133.21 |
| control-blocking | 260 | - | - | - | - | - | 230.06 | 131.77 |
| head-blocking | 100 | - | - | - | - | - | 229.33 | 133.66 |
| head-blocking | 180 | - | - | - | - | - | 237.17 | 174.45 |
| head-blocking | 260 | - | - | - | - | - | 239.59 | 189.50 |

| Arm | Steady frames | Limited samples | Worst late start (ms) |
|---|---:|---:|---:|
| head-steady-1 | 225 | 0 | 0.00 |
| head-steady-2 | 225 | 0 | 0.00 |
