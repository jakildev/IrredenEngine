# Event-cursor pick merge-pair captures

Recorded by Codex (gpt-6-astra), 2026-12-14, Apple M4 Max, macOS 27.2.1,
Metal, Release, offscreen. Parent: 69a990038e67b436f013ea77b079e691d33315e5.
Head: 75d9d3e2edb990c5ccc0655b34999275dd5d7d74. Frame overlap is at its default.

The ShapeDebug pairs cover every nonzero reference-delta frame in the full
190-check sweeps. Each capture reproduces its full sweep's recorded reference
metrics, and every parent/head pair has zero pixel delta. shape-pairs.json
records file names, dimensions, identical decoded RGB hashes, warmup and
fixture/camera arguments. The other pixel rows in those sweeps match identical
committed reference images exactly. Structural checks are recorded separately
in the qualification evidence.

Reproduce each fixture with the pinned arm's independent Release build:

    fleet-run --build-dir ARM/build-release --timeout 60 IRShapeDebug --auto-screenshot WARMUP DEMO_ARGS

The pinned manifest supplies shot ordering and fixture defaults. Captures were
retained after clean demo exits. No reference images were updated.

## Nine-yaw CanvasStress pair

All nine parent/head pairs pass `render-compare.py` with per-pixel tolerance 0,
match threshold 100%, maximum delta 0, and matching decoded RGB hashes.
`yaw-pairs.json` records the capture order, dimensions, file names and hashes.
The scene uses the pinned default CanvasStress fixtures; these are the complete
fixture/camera overrides on both arms:

    fleet-run --build-dir ARM/build-release IRCanvasStress --frozen-pose 0.47 --sweep-yaw 0 6.2831853 9 --auto-screenshot 6

Both commands returned `RESULT=CLEAN`, exit 0. The rendered screenshots are
2560×1440 pixels. Sample numbers identify capture order; they do not assert
additional settled camera angles beyond the requested sweep.
