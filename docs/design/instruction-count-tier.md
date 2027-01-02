# Instruction counts as a second CPU evidence tier

**Question.** On the macOS authoring host, while other worktrees build and run,
does the retired-instruction count of a fixed-work CPU executable vary less
than its wall-clock time does in a quiet window?

**Answer.** Yes, for programs whose work is fixed. With one busy process per
logical CPU beside them, the four fixed-work subjects varied by 0.33 % to
0.88 % in instructions. The same programs varied by 11 % to 29 % in wall time
on a quiet host. The one program that sizes its work from timing varied by
99 %, so it cannot use this tier.

Decision: adopt

`adopt` recommends an instruction-count tier beside the wall-clock perf gate. This
page changes no gate; the last section is the issue that would add the tier.

## Method

`scripts/perf/instruction_count.py` runs each subject under macOS
`/usr/bin/time -l` and records `instructions retired`, `cycles elapsed` and
wall time. The count is for the whole process, start-up included.

| | |
|---|---|
| Host | `Mac16,6`, 14 logical CPUs, macOS 27.2.1 |
| Build | `macos-debug`, first-party code at `-O3`, commit `ec270a679`; both arms ran the same executables (SHA-256 in each manifest) |
| Runs | 20 per subject and arm, interleaved: every subject once, then every subject again |
| Quiet arm | inside one guarded benchmark hold. Record: [`quiet/`](../perf/instruction-count-trial/quiet/manifest.json) |
| Loaded arm | beside 14 busy processes, one per logical CPU, and whatever the other sessions ran. Record: [`loaded/`](../perf/instruction-count-trial/loaded/manifest.json) |

| Subject | Command | Work |
|---|---|---|
| `ir_ref_bench` | `ir_ref_bench` | fixed, 100,000 iterations |
| `ir_ref_bench 101000` | `ir_ref_bench 101000` | fixed, one percent more: the planted change |
| `IREntityTest` | `IrredenEngineTest --gtest_filter=IREntityTest.*` | fixed |
| `StaticWorld` | `IrredenEngineTest --gtest_filter=StaticWorld.*` | fixed |
| `IrredenMathBench` | `IrredenMathBench "trixel origin offsets"`, 10 samples, no warm-up | sized from timing by Catch2: the control, outside the rule |

The rule was fixed before any reading was taken. Spread is
`(max − min) / min` over runs 2 to 20; each subject's first run is recorded and
left out.

- **Steady:** for each of the four fixed-work subjects, the instruction spread
  in the loaded arm is smaller than that subject's wall-time spread in the
  quiet arm.
- **Sensitive:** in the loaded arm, every `ir_ref_bench 101000` count is above
  every `ir_ref_bench` count.

`adopt` needs both. This command recomputes the table and the decision from the
records, and fails if the decision line above disagrees:

```bash
python3 scripts/perf/instruction_count.py --check \
    docs/perf/instruction-count-trial docs/design/instruction-count-tier.md
```

## Results

Each percentage is a spread.

| Subject | Instructions, loaded | Wall time, quiet | Steady | Instructions, quiet | Wall time, loaded |
|---|---|---|---|---|---|
| `ir_ref_bench` | 0.46% | 28.58% | yes | 0.18% | 86.82% |
| `ir_ref_bench 101000` | 0.34% | 11.06% | yes | 0.17% | 31.06% |
| `IREntityTest` | 0.33% | 16.37% | yes | 0.40% | 147.20% |
| `StaticWorld` | 0.88% | 11.79% | yes | 0.21% | 90.74% |
| `IrredenMathBench` | 98.84% | 6.45% | control | 4.53% | 181.85% |

- **Steady: yes.** The closest subject is `StaticWorld`, 0.88 % against
  11.79 %. The 28.58 % of `ir_ref_bench` comes from one slow run (0.077 s). Without
  that run its spread is about 10 %, and the verdict is the same.
- **Sensitive: yes.** Under load, the lowest count with one percent more work was
  752,575,284 and the highest without it was 748,986,736.
- **The first run reads high on some subjects.** `IREntityTest` read 2.7 %
  above its lowest later count in the quiet arm and 3.0 % in the loaded arm.
  `ir_ref_bench` read 0.1 %.
- **Load adds a little.** The median count of each fixed-work subject was 0.1 %
  to 0.5 % higher in the loaded arm.

What the trial does not show:

- Whether a change smaller than one percent can be seen, or whether one percent
  can be seen on a subject other than `ir_ref_bench`.
- That counts from two differently configured builds compare. At the time of the
  trial a separate build of `ir_ref_bench`, with other debug-information settings,
  read about 775 million against 745 million here. The cause was not looked for.
- Anything about Linux or Windows. The tool reads a macOS counter.

## What an instruction count cannot see

The wall-clock perf gate (`perf-gate.yml`, `scripts/perf/`) owns every row.

| Blind spot | Why the count misses it |
|---|---|
| Cache and TLB misses | a load that misses retires as one instruction, the same as one that hits |
| Time spent waiting | a blocked thread retires nothing, so a sleep or a slow read adds almost no count; a thread that spins while it waits adds its spin instead |
| Thread scheduling and parallel speed-up | the count sums all threads, so the same work on one core or ten reads the same |
| GPU time | only CPU instructions are counted |
| Frequency and vector width | one instruction is one count at any clock speed, and a wide vector instruction counts the same as a narrow one |

So a lower count is not proof of a faster program, and a change that trades
instructions for fewer misses reads as a regression.

## Follow-up issue (draft, not filed)

> **perf: add an instruction-count comparison beside the wall-clock gate**
>
> **Scope.** Let a pull request that claims a CPU saving in fixed-work code show
> it on the macOS authoring host without a quiet window. Add a `--compare <base
> records> <head records>` mode to `scripts/perf/instruction_count.py`. It
> reports, per subject, whether every head count lies outside every base count,
> and in which direction. The first run of each subject is left out.
>
> **Subjects.** `ir_ref_bench`, and `IrredenEngineTest` with a `--gtest_filter`
> the plan names. Start with `IREntityTest.*` and `StaticWorld.*`. A subject must
> do fixed work: `IrredenMathBench` and any other Catch2 benchmark is refused,
> because it sizes its work from timing. A filter selects the same tests on both
> sides, so a pull request that adds or removes a test under it names a narrower one.
>
> **Storage.** One record directory per comparison,
> `docs/perf/instruction-count/<host-slug>/<label>/`, with a `base` and a `head`
> manifest. Both sides are built and measured on one host with the same compiler and settings. There is no standing
> baseline, because a count belongs to one build configuration and a stored one
> would go stale with the next compiler.
>
> **Place.** The tier sits beside the wall-clock perf gate and replaces nothing.
> It never turns a pull request green or red by itself, and a criterion about
> time, memory behaviour, parallel work or the GPU still needs the gate or a
> guarded capture. Its `docs/agents/VALIDATION-PERF.md` row says so.
>
> **Acceptance.** The suite proves that overlapping counts read "not moved", that
> separated counts read "moved" with the right direction, and that a timed
> subject is refused. A run on a planted one percent change of each starting
> subject records whether it is seen.
