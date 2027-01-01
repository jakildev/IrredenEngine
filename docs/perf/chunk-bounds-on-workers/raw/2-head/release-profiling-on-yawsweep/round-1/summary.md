| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 11.720 | 11.720–11.720 | n/a |
| frame p95 | 12.920 | 12.920–12.920 | n/a |
| frame p99 | 13.260 | 13.260–13.260 | n/a |
| steady frame avg | 11.960 | 11.960–11.960 | n/a |
| steady frame p95 | 12.980 | 12.980–12.980 | n/a |
| steady frame p99 | 13.260 | 13.260–13.260 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.013 | 0.013–0.013 | n/a |
| frame split RENDER | 3.093 | 3.093–3.093 | n/a |
| frame split GPU | 10.118 | 10.118–10.118 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -1.508 | -1.508–-1.508 | n/a |
| GPU frame commandBufferSpans | 10.118 | 10.118–10.118 | n/a |
| GPU frame envelope | 10.118 | 10.118–10.118 | n/a |
| GPU exclusive stage sum | 29.756 | 29.756–29.756 | n/a |
| GPU bakeSunShadowMap | 0.103 | 0.103–0.103 | n/a |
| GPU buildLightOcclusionGrid | 0.013 | 0.013–0.013 | n/a |
| GPU canvasClear | 0.138 | 0.138–0.138 | n/a |
| GPU cardinalSurfaceFb | 12.085 | 12.085–12.085 | n/a |
| GPU computeLightVolume | 0.261 | 0.261–0.261 | n/a |
| GPU computeSunShadow | 0.030 | 0.030–0.030 | n/a |
| GPU computeVoxelAO | 0.017 | 0.017–0.017 | n/a |
| GPU computeVoxelAoPerAxis | 0.037 | 0.037–0.037 | n/a |
| GPU fbToScreen | 0.029 | 0.029–0.029 | n/a |
| GPU fogToTrixel | 0.015 | 0.015–0.015 | n/a |
| GPU guiToScreen | 0.093 | 0.093–0.093 | n/a |
| GPU lightingOverflow | 0.035 | 0.035–0.035 | n/a |
| GPU lightingToTrixel | 0.014 | 0.014–0.014 | n/a |
| GPU perAxisCellCompact | 0.079 | 0.079–0.079 | n/a |
| GPU perAxisSurfaceFb | 1.960 | 1.960–1.960 | n/a |
| GPU textToTrixel | 0.119 | 0.119–0.119 | n/a |
| GPU trixelToFb | 0.348 | 0.348–0.348 | n/a |
| GPU voxelCardinalElect | 0.578 | 0.578–0.578 | n/a |
| GPU voxelCardinalOcclusion | 1.201 | 1.201–1.201 | n/a |
| GPU voxelCompact | 0.201 | 0.201–0.201 | n/a |
| GPU voxelPerAxisFinalize | 0.556 | 0.556–0.556 | n/a |
| GPU voxelPerAxisOverflow | 2.389 | 2.389–2.389 | n/a |
| GPU voxelPerAxisStore | 0.296 | 0.296–0.296 | n/a |
| GPU voxelStage1 | 5.118 | 5.118–5.118 | n/a |
| GPU voxelStage2 | 0.560 | 0.560–0.560 | n/a |
| GPU voxelSunFaces | 3.483 | 3.483–3.483 | n/a |
| input_to_present mean | 17.016 | 17.016–17.016 | n/a |
| input_to_present p99 | 27.222 | 27.222–27.222 | n/a |
| cursor_to_present mean | 13.669 | 13.669–13.669 | n/a |
| cursor_to_present p99 | 16.007 | 16.007–16.007 | n/a |
| frame_start_to_submit mean | 3.195 | 3.195–3.195 | n/a |
| frame_start_to_submit p99 | 3.786 | 3.786–3.786 | n/a |
| submit_to_present mean | 10.505 | 10.505–10.505 | n/a |
| submit_to_present p99 | 12.812 | 12.812–12.812 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 11.956 | 12.982 | 13.261 | 13.505 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.70 | 0.70–0.70 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (358.800) | 103760 / 0 (296) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 9=79 10=101 11=29 12=16 | 0.0001 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 43.004 | 43.004–43.004 | 46 | 12890.0 |
| bufferStagedBytes | 400755.467 | 400755.467–400755.467 | 2129116 | 112474512.0 |
| bufferStagedGpuCopies | 43.004 | 43.004–43.004 | 46 | 12890.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 28.627 | 28.627–28.627 | 35 | 8565.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 5.929 | 5.929–5.929 | 6 | 1781.0 |
| draws | 10.907 | 10.907–10.907 | 11 | 3272.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 746.9 | 746.9–746.9 |
