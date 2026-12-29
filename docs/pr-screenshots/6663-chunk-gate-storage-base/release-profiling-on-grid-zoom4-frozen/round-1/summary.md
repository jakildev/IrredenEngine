| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 8.370 | 8.370–8.370 | n/a |
| frame p95 | 8.530 | 8.530–8.530 | n/a |
| frame p99 | 9.270 | 9.270–9.270 | n/a |
| steady frame avg | 8.370 | 8.370–8.370 | n/a |
| steady frame p95 | 8.530 | 8.530–8.530 | n/a |
| steady frame p99 | 9.270 | 9.270–9.270 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.014 | 0.014–0.014 | n/a |
| frame split RENDER | 0.824 | 0.824–0.824 | n/a |
| frame split GPU | 7.192 | 7.192–7.192 | n/a |
| frame split Pacing | 4.111 | 4.111–4.111 | n/a |
| frame split Remainder | -3.774 | -3.774–-3.774 | n/a |
| GPU frame commandBufferSpans | 7.192 | 7.192–7.192 | n/a |
| GPU frame envelope | 7.192 | 7.192–7.192 | n/a |
| GPU exclusive stage sum | 7.298 | 7.298–7.298 | n/a |
| GPU bakeSunShadowMap | 0.002 | 0.002–0.002 | n/a |
| GPU buildLightOcclusionGrid | 0.013 | 0.013–0.013 | n/a |
| GPU canvasClear | 0.140 | 0.140–0.140 | n/a |
| GPU computeLightVolume | 0.252 | 0.252–0.252 | n/a |
| GPU computeSunShadow | 0.011 | 0.011–0.011 | n/a |
| GPU computeVoxelAO | 0.015 | 0.015–0.015 | n/a |
| GPU computeVoxelAoPerAxis | 0.034 | 0.034–0.034 | n/a |
| GPU fbToScreen | 0.028 | 0.028–0.028 | n/a |
| GPU fogToTrixel | 0.015 | 0.015–0.015 | n/a |
| GPU guiToScreen | 0.092 | 0.092–0.092 | n/a |
| GPU lightingOverflow | 0.032 | 0.032–0.032 | n/a |
| GPU lightingToTrixel | 0.015 | 0.015–0.015 | n/a |
| GPU perAxisCellCompact | 0.073 | 0.073–0.073 | n/a |
| GPU perAxisSurfaceFb | 0.578 | 0.578–0.578 | n/a |
| GPU textToTrixel | 0.116 | 0.116–0.116 | n/a |
| GPU trixelToFb | 0.181 | 0.181–0.181 | n/a |
| GPU voxelCompact | 0.192 | 0.192–0.192 | n/a |
| GPU voxelPerAxisFinalize | 0.538 | 0.538–0.538 | n/a |
| GPU voxelPerAxisOverflow | 2.255 | 2.255–2.255 | n/a |
| GPU voxelPerAxisStore | 0.289 | 0.289–0.289 | n/a |
| GPU voxelSunFaces | 2.425 | 2.425–2.425 | n/a |
| input_to_present mean | 12.244 | 12.244–12.244 | n/a |
| input_to_present p99 | 17.459 | 17.459–17.459 | n/a |
| cursor_to_present mean | 8.151 | 8.151–8.151 | n/a |
| cursor_to_present p99 | 8.989 | 8.989–8.989 | n/a |
| frame_start_to_submit mean | 0.890 | 0.890–0.890 | n/a |
| frame_start_to_submit p99 | 1.016 | 1.016–1.016 | n/a |
| submit_to_present mean | 7.304 | 7.304–7.304 | n/a |
| submit_to_present p99 | 8.091 | 8.091–8.091 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 15 of each run excluded | 45 | 8.370 | 8.532 | 9.268 | 9.268 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.50 | 0.50–0.50 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 60 / 60 | 0 | 60 | 45.000 (0.000) | 51719 / 0 (60) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 45 / 45 | 1 | 0.00% (0-3) | 4=8 5=4 6=6 7=3 8=23 13=1 | 0.0004 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 43.689 | 43.689–43.689 | 46 | 2611.0 |
| bufferStagedBytes | 577995.822 | 577995.822–577995.822 | 2129116 | 26254612.0 |
| bufferStagedGpuCopies | 43.689 | 43.689–43.689 | 46 | 2611.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 28.933 | 28.933–28.933 | 35 | 1722.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 5.978 | 5.978–5.978 | 6 | 359.0 |
| draws | 11.000 | 11.000–11.000 | 11 | 660.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 734.9 | 734.9–734.9 |
