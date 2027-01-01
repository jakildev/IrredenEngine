| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 21.030 | 21.030–21.030 | n/a |
| frame p95 | 25.650 | 25.650–25.650 | n/a |
| frame p99 | 36.280 | 36.280–36.280 | n/a |
| steady frame avg | 19.360 | 19.360–19.360 | n/a |
| steady frame p95 | 25.560 | 25.560–25.560 | n/a |
| steady frame p99 | 26.100 | 26.100–26.100 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 4.969 | 4.969–4.969 | n/a |
| frame split RENDER | 6.470 | 6.470–6.470 | n/a |
| frame split GPU | 10.189 | 10.189–10.189 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -0.594 | -0.594–-0.594 | n/a |
| GPU frame commandBufferSpans | 10.189 | 10.189–10.189 | n/a |
| GPU frame envelope | 10.189 | 10.189–10.189 | n/a |
| GPU exclusive stage sum | 30.189 | 30.189–30.189 | n/a |
| GPU bakeSunShadowMap | 0.107 | 0.107–0.107 | n/a |
| GPU buildLightOcclusionGrid | 0.021 | 0.021–0.021 | n/a |
| GPU canvasClear | 0.139 | 0.139–0.139 | n/a |
| GPU cardinalSurfaceFb | 11.799 | 11.799–11.799 | n/a |
| GPU computeLightVolume | 0.279 | 0.279–0.279 | n/a |
| GPU computeSunShadow | 0.033 | 0.033–0.033 | n/a |
| GPU computeVoxelAO | 0.018 | 0.018–0.018 | n/a |
| GPU computeVoxelAoPerAxis | 0.045 | 0.045–0.045 | n/a |
| GPU fbToScreen | 0.031 | 0.031–0.031 | n/a |
| GPU fogToTrixel | 0.013 | 0.013–0.013 | n/a |
| GPU guiToScreen | 0.097 | 0.097–0.097 | n/a |
| GPU lightingOverflow | 0.037 | 0.037–0.037 | n/a |
| GPU lightingToTrixel | 0.015 | 0.015–0.015 | n/a |
| GPU perAxisCellCompact | 0.103 | 0.103–0.103 | n/a |
| GPU perAxisSurfaceFb | 1.810 | 1.810–1.810 | n/a |
| GPU textToTrixel | 0.125 | 0.125–0.125 | n/a |
| GPU trixelToFb | 0.350 | 0.350–0.350 | n/a |
| GPU voxelCardinalElect | 0.613 | 0.613–0.613 | n/a |
| GPU voxelCardinalOcclusion | 1.332 | 1.332–1.332 | n/a |
| GPU voxelCompact | 0.259 | 0.259–0.259 | n/a |
| GPU voxelPerAxisFinalize | 0.584 | 0.584–0.584 | n/a |
| GPU voxelPerAxisOverflow | 2.357 | 2.357–2.357 | n/a |
| GPU voxelPerAxisStore | 0.273 | 0.273–0.273 | n/a |
| GPU voxelStage1 | 5.631 | 5.631–5.631 | n/a |
| GPU voxelStage2 | 0.591 | 0.591–0.591 | n/a |
| GPU voxelSunFaces | 3.527 | 3.527–3.527 | n/a |
| input_to_present mean | 21.337 | 21.337–21.337 | n/a |
| input_to_present p99 | 24.301 | 24.301–24.301 | n/a |
| cursor_to_present mean | 17.120 | 17.120–17.120 | n/a |
| cursor_to_present p99 | 19.262 | 19.262–19.262 | n/a |
| frame_start_to_submit mean | 11.031 | 11.031–11.031 | n/a |
| frame_start_to_submit p99 | 14.076 | 14.076–14.076 | n/a |
| submit_to_present mean | 10.849 | 10.849–10.849 | n/a |
| submit_to_present p99 | 12.976 | 12.976–12.976 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 19.357 | 25.556 | 26.105 | 26.493 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.20 | 1.20–1.20 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (358.800) | 95430 / 0 (295) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 4=25 5=19 6=27 7=16 8=23 9=13 10=30 11=32 12=30 13=10 | 0.0004 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 3 | 6.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 41943040 | 67108864.0 |
| bufferStagedPatches | 43.507 | 43.507–43.507 | 47 | 13054.0 |
| bufferStagedBytes | 15932832.978 | 15932832.978–15932832.978 | 36140776 | 4784068324.0 |
| bufferStagedGpuCopies | 44.684 | 44.684–44.684 | 59 | 13586.0 |
| bufferStagedIndexBytes | 444352.284 | 444352.284–444352.284 | 3916032 | 211468544.0 |
| bufferFullReplacements | 27.800 | 27.800–27.800 | 31 | 8339.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 5.973 | 5.973–5.973 | 6 | 1792.0 |
| draws | 10.907 | 10.907–10.907 | 11 | 3272.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 766.9 | 766.9–766.9 |
