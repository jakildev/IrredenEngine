# Main-thread core placement on Apple M4 Max

This record isolates the source of the two-valued Metal latency rows seen on
the Apple M4 Max capture host. It uses the start-core samples added to the
frame-overlap report and classifies logical CPU ids 0–3 as efficiency cores
only for the validated 10-performance-core/4-efficiency-core M4 Max topology.

The result is narrow: repeated 1 ms sleeps before frame start make slow runs
common, while the shipping one-sleep path makes them rare. Lead mode does not
cause the state. No scheduling policy was measured or shipped because both
available policies permanently opt the main thread out of its QoS class.

## Capture

- Release `IRPerfGrid` at `afaa71044adf4977dd0da3fe597acd6934e47b17`.
- Binary SHA-256 `4555ab89115ec52d9bea54bb753072dcd41b767570d3e8fe83e80ee0b22de1c1`.
- Apple M4 Max, macOS 27.2.1, AC power, million-entity voxel-set scene,
  yaw 0, fixed wave, explicit pivot, 300 frames with the first 75 excluded.
- The dispatcher was up but no fleet agent was running. CPU sampling before
  each run read 85–98% idle.
- The host quiet guard was disabled by owner policy. All 158 runs therefore
  record `quiet: unknown`, but every run exited zero and `RESULT=CLEAN`.
- Runs were interleaved by round. The probe ran from 07:19:26Z to 07:22:21Z,
  offscreen from 08:15:22Z to 08:24:03Z, presented from 08:24:04Z to
  08:28:22Z, and the lead pins from 08:28:23Z to 08:35:13Z on 2026-12-19.

The committed [`raw/`](raw/) tree retains each run's report and manifest.
Together they hold the per-run logical-CPU histogram, start modes, workload,
command, hashes, timestamps, power and load readings. Driver logs and derived
summaries are omitted because they duplicate those witnesses.

## Results

A slow run has more than 5% of its 225 steady frame starts on efficiency
cores. `analyze.py` verifies the workload, commit, binary hash, clean exit and
sample count before producing this table.

| Batch | Arm | Runs | Slow runs (>5%) | Over 10% | Median share | Highest share | Mean frame avg |
|---|---|---:|---:|---:|---:|---:|---:|
| probe | one-sleep | 10 | 1 | 1 | 0.00% | 13.78% | 11.434 ms |
| probe | slice-1ms | 10 | 5 | 3 | 4.44% | 55.56% | 11.486 ms |
| offscreen | one-sleep | 30 | 1 | 1 | 0.00% | 40.44% | 11.829 ms |
| offscreen | slice-1ms | 30 | 26 | 23 | 29.78% | 94.22% | 12.087 ms |
| presented | one-sleep | 30 | 1 | 1 | 0.00% | 71.11% | 11.768 ms |
| pins | short-one-sleep | 12 | 0 | 0 | 0.00% | 0.00% | 11.493 ms |
| pins | long-one-sleep | 12 | 0 | 0 | 0.00% | 0.00% | 11.379 ms |
| pins | short-slice-1ms | 12 | 9 | 8 | 23.56% | 44.44% | 11.892 ms |
| pins | long-slice-1ms | 12 | 12 | 10 | 31.56% | 88.89% | 11.629 ms |

Slow runs follow the number of wakeups. With lead mode pinned, the one-sleep
arms produced 0 slow runs in 24, while the 1 ms-slice arms produced 21 in 24.
The result holds in both directions: short lead did not protect the sliced
wait, and long lead did not make the one-sleep wait slow.

The shipping one-sleep path produced 3 slow runs in the 70 unpinned runs.
Each had some long-lead frames, but 65 of the other 67 unpinned runs had none.
Long lead can sustain the state after an efficiency-core start, but it does
not create that start. The 1 ms-slice arm also drifted with host state: it
produced 5 slow runs in 10 at 07:20Z and 26 in 30 about an hour later, while
an earlier capture with active fleet work produced none in 20.

## Placement control

This capture measures no placement lever. The candidates considered for the
main thread were `SCHED_RR` and Mach's time-constraint policy. Applying and
then restoring either policy restores its policy and priority but permanently
loses the thread's QoS class; trying to restore `QOS_CLASS_USER_INTERACTIVE`
then fails with `EPERM`. The time-constraint policy also enters a realtime
band above system UI and audio.

Metal ships the one-sleep path, where the observed state was rare. The record
therefore does not justify paying an irreversible process-lifetime QoS cost,
and the engine cannot force placement using the public controls examined
without that cost. No default behavior or thread-placement policy changes as
part of this record.

## Reproduce the tables

From the repository root:

```bash
python3 docs/perf/main-thread-core-placement/analyze.py
python3 docs/perf/main-thread-core-placement/analyze.py --details
```

The first command regenerates the summary table. `--details` also prints one
row per run with its start-mode counts and complete logical-CPU histogram.
