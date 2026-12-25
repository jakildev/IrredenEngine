# Chunk-gate controls

Build `IRPerfGrid` first, then name its configured tree explicitly. A counts pass uses only the profiling-on arms:

```bash
python3 scripts/perf/chunk_gate_controls.py \
  --tree build-release --profiling on --rounds 1 --frames 60 \
  --output save_files/perf/chunk-gate-controls
```

Omit `--profiling` to run both profiling states. `--dry-run` prints the cases without creating the output directory. The matrix intentionally makes no frame-time claim.

| Spawn order | Zoom | Motion | Purpose |
|---|---:|---|---|
| grid | 4 | frozen | On-screen survivor baseline |
| scattered | 4 | frozen | Same geometry with pool slots dispersed through space |
| grid | 16 | frozen | Off-viewport spatially grouped control |
| scattered | 16 | frozen | Off-viewport dispersed-allocation control |
| grid | 16 | moving | Spatially grouped position-upload control |
| scattered | 16 | moving | Dispersed position-upload control |

Each arm is repeated for the selected profiling state. The verifier proves that every report names the expected build arm, zoom, yaw, and spawn order; contains at least one million entities and a chunk-gate witness; and reports zero overflow drops. Profiling-on frozen pairs must retain identical `Visible + Feeder` counts, scattered arms must admit at least 95% of their chunks, and the zoom-16 grid arm must admit fewer chunks than both its total and the scattered arm. The moving scattered arm must upload more position bytes per frame than the moving grid arm. The summary records entities, survivors, admitted chunks, slots per survivor, and position bytes per frame.
