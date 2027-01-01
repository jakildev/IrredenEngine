# Guarded row comparison

The accepted record for the headless timing criterion. `quiet.report` covers the one hold, and `manifest.json` has every pass and the execution order.

Each cell is the minimum of 40 passes, in milliseconds, for a million one-voxel sets on 10 workers.

| Pair | Children 144 | Children 80 | Fog 144 | Fog 80 |
|---|---:|---:|---:|---:|
| 1 | 6.52 | 5.21 | 6.11 | 4.37 |
| 2 | 6.81 | 5.15 | 6.24 | 4.45 |
| 3 | 6.83 | 6.06 | 6.04 | 5.38 |
| 4 | 8.17 | 5.90 | 7.60 | 5.08 |
| 5 | 7.97 | 5.12 | 7.51 | 4.82 |
| 6 | 7.14 | 5.04 | 7.09 | 4.26 |

Host: AMD Ryzen 9 5950X, Windows 10, GCC 15.2.0 (MSYS2), Release. Base `2faab5387`, head `00a27f0ff`.

## Reproduce on native Windows

`rows.cpp` in the parent directory is compiled unchanged. The two scripts here replace `build_rows.py` and `compare_rows.py`, which use the macOS linker flag, compiler path and executable name. The pairing, the checks and the pass rule are the same.

Run from the PR checkout. `$KIT` is the parent directory and `$ARMS` is an empty directory. The base headers are `git archive 2faab5387 engine`, unpacked into `$ARMS/base-src`.

```sh
fleet-build --release --target IrredenEngine
python3 $KIT/guarded/build_rows_win.py build-release $ARMS/base-src $ARMS/base $KIT/rows.cpp
python3 $KIT/guarded/build_rows_win.py build-release . $ARMS/head $KIT/rows.cpp
env ROWS_CPU="<cpu model>" ir-acquire --quiet-guard --quiet-report build/rows/evidence/quiet.report benchmark -- python3 $KIT/guarded/compare_rows.py --base $ARMS/base --head $ARMS/head --output build/rows/evidence
python3 scripts/perf/capture_evidence.py build/rows/evidence
```

The build script also fails if either arm includes an engine header from outside its own tree. Both arms link the same support libraries, built at the head.
