# Plan-time jitter evidence, engine issue 6515

Captured 2026-12-25 on the macOS fleet host (Apple M4 Max, Metal, 2560 by 1440
offscreen output) from `IRShapeDebug` built in a clean worktree at
`origin/master` `226777a634cc0cfde45f56aaa56aa0ce23daaee6`. Every run closed
`RESULT=CLEAN`.

## How each row was produced

The sweep's own argument list, through `fleet-run`:

    IRShapeDebug --spin-shape <shape> --pivot-origin --spin-yaw 30 --auto-screenshot 360 --zoom 8

The 360 centre crops (720 by 720) were scored exactly as
`scripts/dev/shape-rotate-jitter-sweep` scores them:

    python3 scripts/render-jitter-metric.py <crops> --roi 180,180,360,360 --max-jitter 4.0 --diff-out <heatmap>

A heatmap pixel is the mean second temporal difference of luminance at that
pixel over the sweep, interior pixels only; 32 luminance units or more is
white.

## Files

| File | What it is |
|---|---|
| `heat-ellipsoid-as-swept.png` | `--diff-out` of the ellipsoid row on master: `jitter_score` 7.8782, `flicker_p95` 17.6899, `flicker_frac` 0.7196 |
| `heat-curved_panel-as-swept.png` | `--diff-out` of the curved_panel row on master: 14.2467, 22.8212, 0.8956 |
| `heat-ellipsoid-probe.png` | the same row under the probe: 1.4047, 2.1117, 0.0006 |
| `heat-curved_panel-probe.png` | the same row under the probe: 1.8761, 3.1341, 0.0749 |
| `ellipsoid-master-vs-probe.png` | the scored region at yaw 0, 30 and 45, native pixels, master above the probe |
| `curved_panel-master-vs-probe.png` | the same for curved_panel |
| `probe_patch.py` | the scratch patch that makes the probe; mode `owned` is the one scored |

## The probe

A copy of the built demo directory whose Metal lighting body was patched by
`probe_patch.py owned <shape>`: inside the shape-receiver variant, under
residual yaw on the main canvas, a texel with a valid retained shape owner is
lit with the central-difference gradient of `evaluateSDF` for the fixture's
type and parameters, taken at the world position the kernel recovers from the
stored depth. Nothing else differs from master. The patch was never applied
to the repository.

## sha256 (first 16 hex digits)

- `curved_panel-master-vs-probe.png` 593dd3aa5f218057
- `ellipsoid-master-vs-probe.png` 96334c22f6986722
- `heat-curved_panel-as-swept.png` 01a356a6ed88ff78
- `heat-curved_panel-probe.png` 39b997aaec62b8bd
- `heat-ellipsoid-as-swept.png` aa4b9af200356b19
- `heat-ellipsoid-probe.png` cd695bb955175c06
- `probe_patch.py` 8d71534180334bc4
