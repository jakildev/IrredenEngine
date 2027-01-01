| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 16.900 | 16.900–16.900 | n/a |
| frame p95 | 23.440 | 23.440–23.440 | n/a |
| frame p99 | 36.690 | 36.690–36.690 | n/a |
| steady frame avg | 14.530 | 14.530–14.530 | n/a |
| steady frame p95 | 15.970 | 15.970–15.970 | n/a |
| steady frame p99 | 16.200 | 16.200–16.200 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 4.556 | 4.556–4.556 | n/a |
| frame split RENDER | 4.976 | 4.976–4.976 | n/a |
| frame split GPU | 9.962 | 9.962–9.962 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -2.589 | -2.589–-2.589 | n/a |
| GPU frame commandBufferSpans | 9.962 | 9.962–9.962 | n/a |
| GPU frame envelope | 9.962 | 9.962–9.962 | n/a |
| GPU exclusive stage sum | 29.002 | 29.002–29.002 | n/a |
| GPU bakeSunShadowMap | 0.113 | 0.113–0.113 | n/a |
| GPU buildLightOcclusionGrid | 0.025 | 0.025–0.025 | n/a |
| GPU canvasClear | 0.146 | 0.146–0.146 | n/a |
| GPU cardinalSurfaceFb | 11.049 | 11.049–11.049 | n/a |
| GPU computeLightVolume | 0.282 | 0.282–0.282 | n/a |
| GPU computeSunShadow | 0.035 | 0.035–0.035 | n/a |
| GPU computeVoxelAO | 0.020 | 0.020–0.020 | n/a |
| GPU computeVoxelAoPerAxis | 0.040 | 0.040–0.040 | n/a |
| GPU fbToScreen | 0.030 | 0.030–0.030 | n/a |
| GPU fogToTrixel | 0.013 | 0.013–0.013 | n/a |
| GPU guiToScreen | 0.093 | 0.093–0.093 | n/a |
| GPU lightingOverflow | 0.037 | 0.037–0.037 | n/a |
| GPU lightingToTrixel | 0.015 | 0.015–0.015 | n/a |
| GPU perAxisCellCompact | 0.098 | 0.098–0.098 | n/a |
| GPU perAxisSurfaceFb | 1.704 | 1.704–1.704 | n/a |
| GPU textToTrixel | 0.125 | 0.125–0.125 | n/a |
| GPU trixelToFb | 0.345 | 0.345–0.345 | n/a |
| GPU voxelCardinalElect | 0.616 | 0.616–0.616 | n/a |
| GPU voxelCardinalOcclusion | 1.185 | 1.185–1.185 | n/a |
| GPU voxelCompact | 0.248 | 0.248–0.248 | n/a |
| GPU voxelPerAxisFinalize | 0.562 | 0.562–0.562 | n/a |
| GPU voxelPerAxisOverflow | 2.400 | 2.400–2.400 | n/a |
| GPU voxelPerAxisStore | 0.266 | 0.266–0.266 | n/a |
| GPU voxelStage1 | 5.449 | 5.449–5.449 | n/a |
| GPU voxelStage2 | 0.558 | 0.558–0.558 | n/a |
| GPU voxelSunFaces | 3.550 | 3.550–3.550 | n/a |
| input_to_present mean | 21.326 | 21.326–21.326 | n/a |
| input_to_present p99 | 32.006 | 32.006–32.006 | n/a |
| cursor_to_present mean | 15.322 | 15.322–15.322 | n/a |
| cursor_to_present p99 | 18.035 | 18.035–18.035 | n/a |
| frame_start_to_submit mean | 8.972 | 8.972–8.972 | n/a |
| frame_start_to_submit p99 | 10.014 | 10.014–10.014 | n/a |
| submit_to_present mean | 10.484 | 10.484–10.484 | n/a |
| submit_to_present p99 | 12.814 | 12.814–12.814 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 14.525 | 15.971 | 16.199 | 16.266 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.00 | 1.00–1.00 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (358.800) | 101880 / 0 (295) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 4=9 5=26 6=23 7=26 8=24 9=28 10=23 11=16 12=24 13=26 | 0.0013 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 3 | 6.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 41943040 | 67108864.0 |
| bufferStagedPatches | 43.862 | 43.862–43.862 | 47 | 13137.0 |
| bufferStagedBytes | 16186080.729 | 16186080.729–16186080.729 | 36140776 | 4843157768.0 |
| bufferStagedGpuCopies | 45.062 | 45.062–45.062 | 61 | 13674.0 |
| bufferStagedIndexBytes | 444347.733 | 444347.733–444347.733 | 3916032 | 211466496.0 |
| bufferFullReplacements | 28.560 | 28.560–28.560 | 35 | 8515.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 5.893 | 5.893–5.893 | 6 | 1774.0 |
| draws | 10.907 | 10.907–10.907 | 11 | 3272.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 766.9 | 766.9–766.9 |
