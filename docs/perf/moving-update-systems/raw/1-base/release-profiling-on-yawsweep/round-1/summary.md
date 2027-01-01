| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 11.430 | 11.430–11.430 | n/a |
| frame p95 | 13.410 | 13.410–13.410 | n/a |
| frame p99 | 14.490 | 14.490–14.490 | n/a |
| steady frame avg | 11.540 | 11.540–11.540 | n/a |
| steady frame p95 | 13.630 | 13.630–13.630 | n/a |
| steady frame p99 | 14.490 | 14.490–14.490 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.037 | 0.037–0.037 | n/a |
| frame split RENDER | 2.714 | 2.714–2.714 | n/a |
| frame split GPU | 9.747 | 9.747–9.747 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -1.064 | -1.064–-1.064 | n/a |
| GPU frame commandBufferSpans | 9.747 | 9.747–9.747 | n/a |
| GPU frame envelope | 9.747 | 9.747–9.747 | n/a |
| GPU exclusive stage sum | 34.108 | 34.108–34.108 | n/a |
| GPU bakeSunShadowMap | 0.101 | 0.101–0.101 | n/a |
| GPU buildLightOcclusionGrid | 0.017 | 0.017–0.017 | n/a |
| GPU canvasClear | 0.219 | 0.219–0.219 | n/a |
| GPU cardinalSurfaceFb | 14.232 | 14.232–14.232 | n/a |
| GPU computeLightVolume | 0.237 | 0.237–0.237 | n/a |
| GPU computeSunShadow | 0.025 | 0.025–0.025 | n/a |
| GPU computeVoxelAO | 0.016 | 0.016–0.016 | n/a |
| GPU computeVoxelAoPerAxis | 0.037 | 0.037–0.037 | n/a |
| GPU fbToScreen | 0.029 | 0.029–0.029 | n/a |
| GPU fogToTrixel | 0.013 | 0.013–0.013 | n/a |
| GPU guiToScreen | 0.095 | 0.095–0.095 | n/a |
| GPU lightingOverflow | 0.029 | 0.029–0.029 | n/a |
| GPU lightingToTrixel | 0.014 | 0.014–0.014 | n/a |
| GPU perAxisCellCompact | 0.092 | 0.092–0.092 | n/a |
| GPU perAxisSurfaceFb | 1.902 | 1.902–1.902 | n/a |
| GPU textToTrixel | 0.089 | 0.089–0.089 | n/a |
| GPU trixelToFb | 0.707 | 0.707–0.707 | n/a |
| GPU voxelCardinalElect | 0.715 | 0.715–0.715 | n/a |
| GPU voxelCardinalOcclusion | 1.417 | 1.417–1.417 | n/a |
| GPU voxelCompact | 0.247 | 0.247–0.247 | n/a |
| GPU voxelPerAxisFinalize | 0.548 | 0.548–0.548 | n/a |
| GPU voxelPerAxisOverflow | 2.374 | 2.374–2.374 | n/a |
| GPU voxelPerAxisStore | 0.281 | 0.281–0.281 | n/a |
| GPU voxelStage1 | 6.491 | 6.491–6.491 | n/a |
| GPU voxelStage2 | 0.654 | 0.654–0.654 | n/a |
| GPU voxelSunFaces | 3.530 | 3.530–3.530 | n/a |
| input_to_present mean | 16.472 | 16.472–16.472 | n/a |
| input_to_present p99 | 28.169 | 28.169–28.169 | n/a |
| cursor_to_present mean | 12.991 | 12.991–12.991 | n/a |
| cursor_to_present p99 | 17.837 | 17.837–17.837 | n/a |
| frame_start_to_submit mean | 2.882 | 2.882–2.882 | n/a |
| frame_start_to_submit p99 | 5.989 | 5.989–5.989 | n/a |
| submit_to_present mean | 10.208 | 10.208–10.208 | n/a |
| submit_to_present p99 | 13.105 | 13.105–13.105 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 11.542 | 13.626 | 14.489 | 18.868 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.70 | 0.70–0.70 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (358.800) | 103760 / 0 (297) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 61.33% (0-3) | 0=35 1=42 2=26 3=35 9=29 10=24 11=19 12=12 13=3 | 0.0031 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 44.636 | 44.636–44.636 | 46 | 13391.0 |
| bufferStagedBytes | 1647430.009 | 1647430.009–1647430.009 | 2129116 | 496300124.0 |
| bufferStagedGpuCopies | 44.636 | 44.636–44.636 | 46 | 13391.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 31.609 | 31.609–31.609 | 35 | 9478.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 5.711 | 5.711–5.711 | 6 | 1712.0 |
| draws | 10.907 | 10.907–10.907 | 11 | 3272.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 746.9 | 746.9–746.9 |
