# Debug standard library hardening cost

On an Apple M4 Max running macOS 27.2.1, the Metal build of `IRPerfGrid`
used the `macos-debug` preset with Apple Clang 21 and `-O3`. The base was
`28ca0a10e` and the hardened build was `8205a2ed2`. Both trees were clean.

```sh
python3 scripts/perf/stage_capture.py --quiet-guard --base <base> --head <head> \
  --config default --rounds 4 --frames 600 --out docs/perf/stdlib-hardening-cost
python3 scripts/perf/capture_evidence.py docs/perf/stdlib-hardening-cost
```

The [capture](report.md) completed four interleaved rounds per side under
one [guarded hold](quiet.report). All nine evidence records passed.

| Zoom | Base steady frame (ms) | Hardened (ms) |
|---|---:|---:|
| 1 | 8.470 | 8.475 |
| 4 | 8.330 | 8.330 |

No stage met the movement rule across both cells. The rounds separated
for `voxelCompact` at zoom 1 (faster) and `trixelToFb` at zoom 4 (slower).
Both overlapped at the other zoom. These readings cover this workload and host.
