# A guarded stage capture from a dispatched pane

One A/A run of `stage_capture.py`, taken by a dispatched worker on the macOS
fleet host while the fleet ran, to show that a plan-named capture works end to
end under [Timing captures](../../agents/VALIDATION-PERF.md#timing-captures).
It is a control: base and head are the same checkout, so it measures no change.

```
python3 scripts/perf/stage_capture.py --quiet-guard --base <checkout> --head <checkout> \
  --config default --rounds 4 --frames 120 --out <dir>
```

| Reading | Value |
|---|---|
| Host | `darwin-arm64-m4-max-m4-max`, macOS 27.2.1, mains power |
| Build | `macos-debug` (Debug), `IRPerfGrid` |
| Verdict | `GUARDED`, exit 0, first attempt; four of four rounds a side |
| Requested, barrier, released (UTC, 2026-12-29) | 01:08:39, 01:10:40, 01:12:07 |
| Request to barrier | 121 s |
| Hold | 86 s |
| Dispatch closed, with 30 s of linger | 238 s |
| Stages moved | none |

[`report.md`](report.md) is the tool's report and [`quiet.report`](quiet.report)
the hold's verdict. The per-run logs are left out; every run's manifest and cell
reports are here. Check it with
`python3 scripts/perf/capture_evidence.py docs/perf/guarded-stage-capture`.
