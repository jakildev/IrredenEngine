# The block of slower frames in hosted perf-grid launches

On GitHub's hosted Linux runners, the first launch of a freshly linked
executable carries 6 to 13 s of frames that are about 1.3 times slower than the
rest of its run. A process of the runner itself takes one of the four hardware
threads for that time. The next launch of the same file does not have it.

## Reading it

`scripts/perf/slow_block_census.py` applies the detection rule to run
directories or to the `perf-baseline` history. A frame after the first is slow
when it is over 1.15 times the lower quartile of its launch; five or more slow
frames make a block.

Over the 455 captures up to `perf-baseline` commit `a885625cd`:

| Cell, grid 64 | Launch of the file in the hosted matrix | With a block |
|---|---|---:|
| `IRLuaPerfGrid` zoom 1 | first | 270 of 270 |
| `IRPerfGrid` zoom 1 | first, with a cold shader cache | 85 of 455 |
| `IRPerfGrid` and `IRLuaPerfGrid` zoom 4 | second | 0 of 725 |

Zoom and launch order cannot be told apart in that matrix, so the control below
varies launch order.

## The control

Four hosted jobs (two EPYC 7763, one EPYC 9V74, one Xeon 6973P-C) ran
`IRPerfGrid` at grid 64 with a warm shader cache: 60 frames at zoom 1, 40 at
zoom 4.

| Arm | Launches with a block |
|---|---:|
| A: relink, launch zoom 1 | 16 of 16 |
| B: launch the same file again | 1 of 16 |
| C: relink, launch zoom 4 | 8 of 8 |
| C, then zoom 1 of the same file | 0 of 8 |
| D: relink, wait 45 s, launch zoom 1 | 4 of 4 |

- Zoom is not part of the cause: a zoom 4 launch has the block when it is the
  first one, and the zoom 1 launch after it does not.
- The launch starts the work, not the link: 45 s of waiting changes nothing.
- One A and one B launch per job ran without the sampler described next. All
  four A launches had the block and none of the B launches did, so the sampler
  does not cause it.

## What takes the CPU

A sampler read every thread's CPU time from `/proc` about 2.4 times a second
during the other launches.

| | First launch after a relink (24 sampled) | Later launch of the file (20 sampled) |
|---|---|---|
| Launches where `provjobd` used over half a core | 24 | 0 |
| `provjobd` CPU time in the launch | 8.2 to 12.5 core-seconds | 0.4 to 0.9 core-seconds |
| Its highest sample | 1.05 to 1.12 cores | 0.07 to 0.17 cores |
| When it ran, from the launch | starts at 1.4 to 10.5 s, ends at 9.2 to 22.7 s | |

During the slow frames `provjobd` holds one core and a zoom 1 demo falls from
about 2.9 to about 2.3 cores. Steal time is zero in every launch.

The process is `/tmp/provjobd<digits>`, started as root through `sudo` by
`/opt/hca/hosted-compute-agent`, the runner image's own service. What it does
with the CPU time is not known: no public description of it was found, and the
sampler sees time, not activity.

The first launch in a job, with a cold shader cache, has the same `provjobd`
burst (4 of 4) and no block. The burst ends before the first recorded frame
does, and that frame is the shader compile, so the frame series hides it.

## The one block without a burst

One B launch, on the EPYC 9V74, passes the five-frame rule with 16 slow frames.
`provjobd` was idle through it, no other process gained CPU time and steal was
zero, so its cause is not known. Its slow frames are 1.17 times its normal ones.
The blocks with a burst read 1.23 to 1.42, and all 270 blocks of the
`IRLuaPerfGrid` zoom 1 cell in the history read 1.23 or more. The census prints
this ratio so the two can be told apart.

## What it does to a comparison

The block adds a median 7.6% to the frame time of the `IRLuaPerfGrid` zoom 1
cell and 2.0% to `IRLuaPerfGridEval` at grid 16. Two measurements of one
unchanged program differ by about that much when only one of them has it.

## What the gate does about it

Before a matrix is timed, `ci_gate.py` gives each binary the job has just linked
one untimed launch whose recorded frames last at least 35 s, longer than the
latest end of a burst seen above. `ci_pair.py` does the same for each side it
rebuilds.

- The frame count is sized to the runner: from its reference-bench reading for
  the first launch, from a measured frame time after that. A launch that ends
  too soon is repeated at the frame time it measured.
- The first head's launches use a throwaway shader cache. Its first timed cell
  still pays the cold shader compile and stays comparable with stored captures.
- A capture taken before this carries the block. Until a runner class has a newer
  one, `IRLuaPerfGrid` zoom 1 reads about 8% better against it and
  `IRLuaPerfGridEval` at grid 16 about 2%, which can earn a pull request a
  `perf:improved` label it did not cause.

Eight hosted jobs on four runner classes measured the result. None of 28 timed
grid 64 zoom 1 cells has a block: eight `IRLuaPerfGrid` cells of a first head, and
ten of each binary from rebuilt sides. `IRLuaPerfGridEval` at grid 16 has none in
six, against 20 of 26 stored captures.

The launches add 141 to 175 s to a matrix that settles three binaries and 87 to
110 s to one that settles two.
A pull request over the threshold against its stored capture measures two or four
more matrices, each of which settles three binaries again.
