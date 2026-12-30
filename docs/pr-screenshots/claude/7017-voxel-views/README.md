# Resident row comparison

Run from the PR checkout on macOS with the Makefiles Release preset, after
fetching origin/master. Use an empty output directory. Set ROWS_CPU from
host inventory before acquiring the guard. The worker sandbox denies CPU
brand discovery via sysctl.

The fixture compiles the shipped header-defined ticks and component from
each revision into separate executables. Both use the same optimized support
libraries and flags from the Release test target. The base header tree comes
from the merge base, with no checkout switch. Pass the path containing these
three source files as FIXTURE.

```sh
fleet-build --release --target IrredenEngineTest
base=$(git merge-base HEAD origin/master)
mkdir -p build/rows-base-src
git archive "$base" engine | tar -x -C build/rows-base-src
python3 "$FIXTURE/build_rows.py" build-release build/rows-base-src build-release-base/rows
python3 "$FIXTURE/build_rows.py" build-release . build-release-head/rows
export ROWS_CPU="Apple M4 Max"   # use the actual host model
mkdir -p "$OUT"
ir-acquire --quiet-guard --quiet-report "$OUT/quiet.report" benchmark -- python3 "$FIXTURE/compare_rows.py" --base build-release-base/rows --head build-release-head/rows --output "$OUT"
python3 scripts/perf/capture_evidence.py "$OUT"
```

The two timers cover only the whole-node tick calls. Ten untimed iterations
precede 40 recorded iterations. Initial fog stamping checks every BODY
carrier. Each timed iteration must produce one million pending position
writes and evaluations, with zero restamps. The sum is the x coordinate
over all global positions. Each pair compares the minimum nanoseconds for
each tick. Every head minimum must be at or below its paired base minimum.
Only an accepted manifest under a GUARDED report counts.
