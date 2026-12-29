# Occlusion-grid reuse on the settled million scene

One guarded run of the million-voxel scene with ambient occlusion on and no
voxel writes, taken with the
[full-window reuse](../../design/light-volume-propagation-domain.md#occlusion-grid-reuse-with-ambient-occlusion)
in place. The pass mark was a mean `BuildLightOcclusionGrid` of at most 1.0 ms
with no chunks visited.

```
python3 scripts/perf/repeat_profile.py --target IRPerfGrid --release --quiet-guard \
  --allow-unsupported-gpu-frame --repeats 1 --timeout 120 --output <dir> -- \
  --auto-profile 300 --config-preset configs/perf/million-frames-in-flight-1-unpaced.lua \
  --yaw 0 --no-overlay --pivot-origin --window-mode offscreen --wave-freeze
```

| Setting | Value |
|---|---|
| Host | Windows 10 (19045), RTX 3060 Ti, OpenGL, mains power |
| Build | Release, commit `55eae79ba` |
| Viewport | 1280 × 720 offscreen, zoom 4, yaw 0 |
| Scene | 100³ voxel sets, all settled static, wave frozen, one frame in flight, unpaced |
| Verdict | `guarded`, clean exit, first attempt |

| Reading over 300 frames | Mean | Max |
|---|---:|---:|
| `BuildLightOcclusionGrid` | 0.159 ms | 0.556 ms |
| of which upload | 0.143 ms | 0.476 ms |
| Chunks visited | 0 | 0 |
| Chunks total | 3907 | 3907 |
| CPU time, frame start to submit | 1.166 ms | 3.447 ms |
| Whole frame | 14.37 ms | 15.47 ms |

OpenGL has no whole-frame GPU timer with stage timing off, so there is no direct
GPU reading: the frame's 13.26 ms remainder includes the GPU's time and is not a
measurement of it. Voxel writes were zero on all 300 frames; a frame that writes
any voxel still pays the full walk, which this record does not measure.

[`run-1.txt`](run-1.txt) is the profile report and [`manifest.json`](manifest.json)
the tree, binary and guard record. The run log is left out. Check the record with
`python3 scripts/perf/capture_evidence.py docs/perf/occlusion-grid-reuse`.
