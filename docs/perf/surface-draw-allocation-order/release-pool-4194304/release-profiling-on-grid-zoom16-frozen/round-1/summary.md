| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 12.770 | 12.770–12.770 | n/a |
| frame p95 | 14.270 | 14.270–14.270 | n/a |
| frame p99 | 14.670 | 14.670–14.670 | n/a |
| steady frame avg | 12.480 | 12.480–12.480 | n/a |
| steady frame p95 | 14.020 | 14.020–14.020 | n/a |
| steady frame p99 | 14.630 | 14.630–14.630 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.023 | 0.023–0.023 | n/a |
| frame split RENDER | 1.001 | 1.001–1.001 | n/a |
| frame split GPU | 12.257 | 12.257–12.257 | n/a |
| frame split Pacing | 0.194 | 0.194–0.194 | n/a |
| frame split Remainder | -0.704 | -0.704–-0.704 | n/a |
| GPU frame commandBufferSpans | 12.257 | 12.257–12.257 | n/a |
| GPU frame envelope | 12.257 | 12.257–12.257 | n/a |
| GPU exclusive stage sum | 14.053 | 14.053–14.053 | n/a |
| GPU bakeSunShadowMap | 1.525 | 1.525–1.525 | n/a |
| GPU buildLightOcclusionGrid | 0.016 | 0.016–0.016 | n/a |
| GPU canvasClear | 0.120 | 0.120–0.120 | n/a |
| GPU computeLightVolume | 0.392 | 0.392–0.392 | n/a |
| GPU computeSunShadow | 0.033 | 0.033–0.033 | n/a |
| GPU computeVoxelAO | 0.014 | 0.014–0.014 | n/a |
| GPU computeVoxelAoPerAxis | 0.264 | 0.264–0.264 | n/a |
| GPU fbToScreen | 0.028 | 0.028–0.028 | n/a |
| GPU fogToTrixel | 0.011 | 0.011–0.011 | n/a |
| GPU guiToScreen | 0.093 | 0.093–0.093 | n/a |
| GPU lightingOverflow | 0.034 | 0.034–0.034 | n/a |
| GPU lightingToTrixel | 0.014 | 0.014–0.014 | n/a |
| GPU perAxisCellCompact | 0.101 | 0.101–0.101 | n/a |
| GPU perAxisSurfaceFb | 5.663 | 5.663–5.663 | n/a |
| GPU textToTrixel | 0.124 | 0.124–0.124 | n/a |
| GPU trixelToFb | 1.548 | 1.548–1.548 | n/a |
| GPU voxelCompact | 0.116 | 0.116–0.116 | n/a |
| GPU voxelPerAxisFinalize | 0.126 | 0.126–0.126 | n/a |
| GPU voxelPerAxisOverflow | 0.626 | 0.626–0.626 | n/a |
| GPU voxelPerAxisStore | 0.097 | 0.097–0.097 | n/a |
| GPU voxelSunFaces | 3.109 | 3.109–3.109 | n/a |
| input_to_present mean | 17.488 | 17.488–17.488 | n/a |
| input_to_present p99 | 29.762 | 29.762–29.762 | n/a |
| cursor_to_present mean | 14.409 | 14.409–14.409 | n/a |
| cursor_to_present p99 | 17.719 | 17.719–17.719 | n/a |
| frame_start_to_submit mean | 2.136 | 2.136–2.136 | n/a |
| frame_start_to_submit p99 | 5.591 | 5.591–5.591 | n/a |
| submit_to_present mean | 12.340 | 12.340–12.340 | n/a |
| submit_to_present p99 | 14.477 | 14.477–14.477 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 15 of each run excluded | 45 | 12.482 | 14.021 | 14.630 | 14.630 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.80 | 0.80–0.80 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 60 / 60 | 0 | 60 | 45.000 (0.000) | 5135 / 0 (59) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 45 / 45 | 1 | 0.00% (0-3) | 4=6 5=10 6=5 7=14 8=9 12=1 | 0.0004 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 42.244 | 42.244–42.244 | 43 | 2501.0 |
| bufferStagedBytes | 1658168.622 | 1658168.622–1658168.622 | 2129068 | 74861668.0 |
| bufferStagedGpuCopies | 42.244 | 42.244–42.244 | 43 | 2501.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 32.889 | 32.889–32.889 | 35 | 1900.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 5.578 | 5.578–5.578 | 6 | 341.0 |
| draws | 11.000 | 11.000–11.000 | 11 | 660.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 942.9 | 942.9–942.9 |
