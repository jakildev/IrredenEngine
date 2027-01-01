# Stage capture

| Checkout | Path | Commit | Dirty |
|---|---|---|---|
| tool | `/Users/evinjkill/src/IrredenEngine/.claude/worktrees/pool-7` | `8205a2ed2fd1a7b9bed8607039273e90764cd623` | no |
| base | `/Users/evinjkill/src/IrredenEngine/.claude/worktrees/pool-7/save_files/stdlib-base` | `28ca0a10e67c1c0a1dd59ccc8a1a5f358b34bf99` | no |
| head | `/Users/evinjkill/src/IrredenEngine/.claude/worktrees/pool-7` | `8205a2ed2fd1a7b9bed8607039273e90764cd623` | no |

- Guard: GUARDED
- Runs: `perf_grid_matrix.sh --quick`, 600 frames a cell
- Rounds: 4 requested; completed: `default` 4
- Deadline: the held quiet record's barrier_at + max_seconds; budget stop: none
- Wall time: 10 min 12 s
- Configurations:
  - `default`: target `IRPerfGrid`; stages all rows; demo args `(none)`; render variables none
- Failed runs: none
- Missing cell reports: none

## Summary

No stage moved in any configuration.

A stage moved only when every head round lies outside every base round, in one direction, in every cell where both sides have its row; a verdict needs 4 rounds a side in each such cell.

## `default`

### `target=IRPerfGrid,zoom=1,sub_mode=full,sub_base=1`

Rounds with a report: base 4, head 4. Steady frame (ms): base 8.470, head 8.475. commandBufferSpans (ms): base 3.833, head 3.655.

| Stage | Base median (ms) | Head median (ms) | Change | Base spread (ms) | Cell |
|---|---:|---:|---:|---|---|
| canvasClear | 0.184 | 0.172 | -6.5% | 0.181–0.229 | overlap |
| voxelCompact | 0.129 | 0.116 | -9.7% | 0.125–0.129 | faster |
| voxelStage1 | 0.241 | 0.219 | -9.1% | 0.228–0.270 | overlap |
| voxelCardinalOcclusion | 0.168 | 0.153 | -8.9% | 0.160–0.181 | overlap |
| voxelCardinalElect | 0.052 | 0.051 | -2.9% | 0.051–0.056 | overlap |
| voxelStage2 | 0.051 | 0.048 | -5.0% | 0.048–0.054 | overlap |
| voxelSunFaces | 0.900 | 0.855 | -4.9% | 0.891–0.971 | overlap |
| textToTrixel | 0.210 | 0.209 | -0.2% | 0.201–0.220 | overlap |
| buildLightOcclusionGrid | 0.034 | 0.035 | +4.5% | 0.024–0.038 | overlap |
| computeVoxelAO | 0.037 | 0.035 | -5.4% | 0.036–0.038 | overlap |
| bakeSunShadowMap | 0.195 | 0.186 | -4.4% | 0.190–0.202 | overlap |
| computeSunShadow | 0.045 | 0.042 | -6.6% | 0.042–0.047 | overlap |
| computeLightVolume | 0.520 | 0.512 | -1.5% | 0.511–0.529 | overlap |
| lightingToTrixel | 0.027 | 0.027 | -1.9% | 0.027–0.027 | overlap |
| fogToTrixel | 0.019 | 0.018 | -5.3% | 0.018–0.019 | overlap |
| trixelToFb | 1.851 | 1.732 | -6.4% | 1.791–2.043 | overlap |
| cardinalSurfaceFb | 3.090 | 2.950 | -4.5% | 3.026–3.330 | overlap |
| fbToScreen | 0.066 | 0.071 | +7.6% | 0.063–0.070 | overlap |
| guiToScreen | 0.204 | 0.211 | +3.7% | 0.201–0.211 | overlap |

### `target=IRPerfGrid,zoom=4,sub_mode=full,sub_base=1`

Rounds with a report: base 4, head 4. Steady frame (ms): base 8.330, head 8.330. commandBufferSpans (ms): base 5.175, head 5.210.

| Stage | Base median (ms) | Head median (ms) | Change | Base spread (ms) | Cell |
|---|---:|---:|---:|---|---|
| canvasClear | 0.131 | 0.122 | -6.9% | 0.122–0.139 | overlap |
| voxelCompact | 0.087 | 0.087 | +0.0% | 0.085–0.087 | overlap |
| voxelStage1 | 1.486 | 1.518 | +2.2% | 1.467–1.491 | slower |
| voxelCardinalOcclusion | 0.462 | 0.465 | +0.6% | 0.454–0.470 | overlap |
| voxelCardinalElect | 0.190 | 0.194 | +2.1% | 0.187–0.197 | overlap |
| voxelStage2 | 0.192 | 0.194 | +0.8% | 0.188–0.208 | overlap |
| voxelSunFaces | 0.984 | 0.984 | -0.1% | 0.977–0.992 | overlap |
| textToTrixel | 0.174 | 0.177 | +1.4% | 0.169–0.188 | overlap |
| buildLightOcclusionGrid | 0.019 | 0.021 | +5.1% | 0.019–0.022 | overlap |
| computeVoxelAO | 0.060 | 0.062 | +3.3% | 0.060–0.064 | overlap |
| bakeSunShadowMap | 0.131 | 0.132 | +0.8% | 0.128–0.139 | overlap |
| computeSunShadow | 0.037 | 0.039 | +4.0% | 0.037–0.039 | overlap |
| computeLightVolume | 0.349 | 0.346 | -1.0% | 0.346–0.359 | overlap |
| lightingToTrixel | 0.033 | 0.032 | -3.0% | 0.031–0.035 | overlap |
| fogToTrixel | 0.016 | 0.016 | +0.0% | 0.016–0.018 | overlap |
| trixelToFb | 3.486 | 3.590 | +3.0% | 3.407–3.533 | slower |
| cardinalSurfaceFb | 4.555 | 4.646 | +2.0% | 4.476–4.609 | overlap |
| fbToScreen | 0.043 | 0.038 | -11.6% | 0.036–0.058 | overlap |
| guiToScreen | 0.117 | 0.114 | -3.4% | 0.108–0.129 | overlap |

| Stage | Verdict | Cells |
|---|---|---:|
| canvasClear | not moved | 2 |
| voxelCompact | not moved | 2 |
| voxelStage1 | not moved | 2 |
| voxelCardinalOcclusion | not moved | 2 |
| voxelCardinalElect | not moved | 2 |
| voxelStage2 | not moved | 2 |
| voxelSunFaces | not moved | 2 |
| textToTrixel | not moved | 2 |
| buildLightOcclusionGrid | not moved | 2 |
| computeVoxelAO | not moved | 2 |
| bakeSunShadowMap | not moved | 2 |
| computeSunShadow | not moved | 2 |
| computeLightVolume | not moved | 2 |
| lightingToTrixel | not moved | 2 |
| fogToTrixel | not moved | 2 |
| trixelToFb | not moved | 2 |
| cardinalSurfaceFb | not moved | 2 |
| fbToScreen | not moved | 2 |
| guiToScreen | not moved | 2 |
