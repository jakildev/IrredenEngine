# Stage capture

| Checkout | Path | Commit | Dirty |
|---|---|---|---|
| tool | `<worktree> | `5b5676120f313643d01faa36b38494c2841aa6c4` | no |
| base | `<worktree> | `5b5676120f313643d01faa36b38494c2841aa6c4` | no |
| head | `<worktree> | `5b5676120f313643d01faa36b38494c2841aa6c4` | no |

A/A control: base and head are the same checkout.

- Guard: GUARDED (e176ba05-4832-4308-90e3-314a35742f65 exempt 0.260 1798506672.417554-1798506674.420934; e176ba05-4832-4308-90e3-314a35742f65 exempt 0.261 1798506673.066059-1798506675.070283)
- Runs: `perf_grid_matrix.sh --quick`, 120 frames a cell
- Rounds: 4 requested; completed: `default` 4
- Deadline: the held quiet record's budget_ends_at; budget stop: none
- Wall time: 3 min 28 s
- Configurations:
  - `default`: target `IRPerfGrid`; stages all rows; demo args `(none)`; render variables none
- Failed runs: none
- Missing cell reports: none

## Summary

No stage moved in any configuration.

A stage moved only when every head round lies outside every base round, in one direction, in every cell where both sides have its row; a verdict needs 4 rounds a side in each such cell.

## `default`

### `target=IRPerfGrid,zoom=1,sub_mode=full,sub_base=1`

Rounds with a report: base 4, head 4. Steady frame (ms): base 8.400, head 8.410. commandBufferSpans (ms): base 4.535, head 4.606.

| Stage | Base median (ms) | Head median (ms) | Change | Base spread (ms) | Cell |
|---|---:|---:|---:|---|---|
| canvasClear | 0.242 | 0.266 | +9.7% | 0.217–0.269 | overlap |
| voxelCompact | 0.178 | 0.176 | -0.8% | 0.163–0.205 | overlap |
| voxelStage1 | 0.263 | 0.272 | +3.4% | 0.244–0.348 | overlap |
| voxelCardinalOcclusion | 0.138 | 0.146 | +6.2% | 0.127–0.159 | overlap |
| voxelCardinalElect | 0.069 | 0.074 | +6.5% | 0.063–0.076 | overlap |
| voxelStage2 | 0.060 | 0.062 | +4.2% | 0.056–0.068 | overlap |
| voxelSunFaces | 1.151 | 1.135 | -1.3% | 1.069–1.368 | overlap |
| textToTrixel | 0.438 | 0.484 | +10.7% | 0.391–0.529 | overlap |
| buildLightOcclusionGrid | 0.083 | 0.091 | +10.2% | 0.042–0.130 | overlap |
| computeVoxelAO | 0.046 | 0.045 | -2.2% | 0.039–0.050 | overlap |
| bakeSunShadowMap | 0.225 | 0.227 | +1.1% | 0.204–0.266 | overlap |
| computeSunShadow | 0.080 | 0.080 | +0.0% | 0.067–0.088 | overlap |
| computeLightVolume | 0.777 | 0.765 | -1.5% | 0.613–0.816 | overlap |
| lightingToTrixel | 0.034 | 0.034 | -1.5% | 0.027–0.035 | overlap |
| fogToTrixel | 0.023 | 0.022 | -2.2% | 0.019–0.024 | overlap |
| trixelToFb | 2.465 | 2.526 | +2.5% | 2.247–2.889 | overlap |
| cardinalSurfaceFb | 3.889 | 3.964 | +1.9% | 3.519–4.373 | overlap |
| fbToScreen | 0.080 | 0.083 | +5.0% | 0.069–0.091 | overlap |
| guiToScreen | 0.244 | 0.256 | +4.7% | 0.227–0.258 | overlap |

### `target=IRPerfGrid,zoom=4,sub_mode=full,sub_base=1`

Rounds with a report: base 4, head 4. Steady frame (ms): base 8.505, head 8.530. commandBufferSpans (ms): base 5.207, head 5.234.

| Stage | Base median (ms) | Head median (ms) | Change | Base spread (ms) | Cell |
|---|---:|---:|---:|---|---|
| canvasClear | 0.116 | 0.115 | -0.9% | 0.114–0.119 | overlap |
| voxelCompact | 0.088 | 0.089 | +1.1% | 0.087–0.092 | overlap |
| voxelStage1 | 1.551 | 1.538 | -0.8% | 1.493–1.583 | overlap |
| voxelCardinalOcclusion | 0.433 | 0.436 | +0.7% | 0.418–0.438 | overlap |
| voxelCardinalElect | 0.187 | 0.189 | +0.8% | 0.180–0.193 | overlap |
| voxelStage2 | 0.191 | 0.194 | +1.8% | 0.189–0.201 | overlap |
| voxelSunFaces | 1.021 | 1.022 | +0.1% | 0.999–1.032 | overlap |
| textToTrixel | 0.317 | 0.301 | -4.9% | 0.293–0.328 | overlap |
| buildLightOcclusionGrid | 0.017 | 0.017 | +0.0% | 0.016–0.028 | overlap |
| computeVoxelAO | 0.057 | 0.057 | +0.0% | 0.057–0.059 | overlap |
| bakeSunShadowMap | 0.108 | 0.111 | +2.3% | 0.107–0.109 | overlap |
| computeSunShadow | 0.041 | 0.041 | -1.2% | 0.040–0.041 | overlap |
| computeLightVolume | 0.352 | 0.349 | -0.9% | 0.342–0.361 | overlap |
| lightingToTrixel | 0.029 | 0.029 | +0.0% | 0.029–0.030 | overlap |
| fogToTrixel | 0.013 | 0.013 | -3.7% | 0.013–0.014 | overlap |
| trixelToFb | 3.648 | 3.658 | +0.3% | 3.534–3.699 | overlap |
| cardinalSurfaceFb | 4.777 | 4.803 | +0.6% | 4.638–4.825 | overlap |
| fbToScreen | 0.036 | 0.056 | +57.7% | 0.032–0.036 | slower |
| guiToScreen | 0.101 | 0.110 | +9.0% | 0.098–0.113 | overlap |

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
