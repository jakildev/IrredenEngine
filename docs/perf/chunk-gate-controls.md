# Chunk-gate controls

Run `python3 scripts/perf/chunk_gate_controls.py --output <directory>` for the grid and scattered million-cell controls. The matrix covers frozen zoom 4 and 16 plus the live-wave zoom-16 arm, with stage timing both enabled and disabled. Its checks prove equal visible survivors, scattered gate admission, off-viewport grid culling, and the live scattered position-upload difference; it intentionally makes no frame-time claim.
