| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 10.410 | 10.410–10.410 | n/a |
| frame p95 | 11.990 | 11.990–11.990 | n/a |
| frame p99 | 12.780 | 12.780–12.780 | n/a |
| steady frame avg | 10.660 | 10.660–10.660 | n/a |
| steady frame p95 | 12.030 | 12.030–12.030 | n/a |
| steady frame p99 | 12.780 | 12.780–12.780 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.015 | 0.015–0.015 | n/a |
| frame split RENDER | 0.968 | 0.968–0.968 | n/a |
| frame split GPU | 9.735 | 9.735–9.735 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -0.304 | -0.304–-0.304 | n/a |
| GPU frame commandBufferSpans | 9.735 | 9.735–9.735 | n/a |
| GPU frame envelope | 9.735 | 9.735–9.735 | n/a |
| GPU exclusive stage sum | 29.414 | 29.414–29.414 | n/a |
| GPU bakeSunShadowMap | 0.105 | 0.105–0.105 | n/a |
| GPU buildLightOcclusionGrid | 0.016 | 0.016–0.016 | n/a |
| GPU canvasClear | 0.136 | 0.136–0.136 | n/a |
| GPU cardinalSurfaceFb | 11.479 | 11.479–11.479 | n/a |
| GPU computeLightVolume | 0.260 | 0.260–0.260 | n/a |
| GPU computeSunShadow | 0.028 | 0.028–0.028 | n/a |
| GPU computeVoxelAO | 0.016 | 0.016–0.016 | n/a |
| GPU computeVoxelAoPerAxis | 0.037 | 0.037–0.037 | n/a |
| GPU fbToScreen | 0.031 | 0.031–0.031 | n/a |
| GPU fogToTrixel | 0.014 | 0.014–0.014 | n/a |
| GPU guiToScreen | 0.096 | 0.096–0.096 | n/a |
| GPU lightingOverflow | 0.036 | 0.036–0.036 | n/a |
| GPU lightingToTrixel | 0.016 | 0.016–0.016 | n/a |
| GPU perAxisCellCompact | 0.094 | 0.094–0.094 | n/a |
| GPU perAxisSurfaceFb | 1.966 | 1.966–1.966 | n/a |
| GPU textToTrixel | 0.119 | 0.119–0.119 | n/a |
| GPU trixelToFb | 0.640 | 0.640–0.640 | n/a |
| GPU voxelCardinalElect | 0.578 | 0.578–0.578 | n/a |
| GPU voxelCardinalOcclusion | 1.171 | 1.171–1.171 | n/a |
| GPU voxelCompact | 0.214 | 0.214–0.214 | n/a |
| GPU voxelPerAxisFinalize | 0.574 | 0.574–0.574 | n/a |
| GPU voxelPerAxisOverflow | 2.361 | 2.361–2.361 | n/a |
| GPU voxelPerAxisStore | 0.307 | 0.307–0.307 | n/a |
| GPU voxelStage1 | 5.077 | 5.077–5.077 | n/a |
| GPU voxelStage2 | 0.530 | 0.530–0.530 | n/a |
| GPU voxelSunFaces | 3.515 | 3.515–3.515 | n/a |
| input_to_present mean | 15.074 | 15.074–15.074 | n/a |
| input_to_present p99 | 25.297 | 25.297–25.297 | n/a |
| cursor_to_present mean | 11.265 | 11.265–11.265 | n/a |
| cursor_to_present p99 | 16.196 | 16.196–16.196 | n/a |
| frame_start_to_submit mean | 1.283 | 1.283–1.283 | n/a |
| frame_start_to_submit p99 | 3.441 | 3.441–3.441 | n/a |
| submit_to_present mean | 10.030 | 10.030–10.030 | n/a |
| submit_to_present p99 | 12.552 | 12.552–12.552 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 10.662 | 12.033 | 12.785 | 16.288 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.60 | 0.60–0.60 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (358.800) | 103760 / 0 (295) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 4=22 5=30 6=47 7=47 8=79 | 0.0003 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 44.338 | 44.338–44.338 | 46 | 13294.0 |
| bufferStagedBytes | 1376503.236 | 1376503.236–1376503.236 | 2129116 | 408015904.0 |
| bufferStagedGpuCopies | 44.338 | 44.338–44.338 | 46 | 13294.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 31.356 | 31.356–31.356 | 35 | 9401.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 5.680 | 5.680–5.680 | 6 | 1698.0 |
| draws | 10.907 | 10.907–10.907 | 11 | 3272.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 746.9 | 746.9–746.9 |
