| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 11.920 | 11.920–11.920 | n/a |
| frame p95 | 13.810 | 13.810–13.810 | n/a |
| frame p99 | 14.540 | 14.540–14.540 | n/a |
| steady frame avg | 12.030 | 12.030–12.030 | n/a |
| steady frame p95 | 13.870 | 13.870–13.870 | n/a |
| steady frame p99 | 14.540 | 14.540–14.540 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.017 | 0.017–0.017 | n/a |
| frame split RENDER | 3.552 | 3.552–3.552 | n/a |
| frame split GPU | 10.073 | 10.073–10.073 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -1.719 | -1.719–-1.719 | n/a |
| GPU frame commandBufferSpans | 10.073 | 10.073–10.073 | n/a |
| GPU frame envelope | 10.073 | 10.073–10.073 | n/a |
| GPU exclusive stage sum | 30.022 | 30.022–30.022 | n/a |
| GPU bakeSunShadowMap | 0.104 | 0.104–0.104 | n/a |
| GPU buildLightOcclusionGrid | 0.014 | 0.014–0.014 | n/a |
| GPU canvasClear | 0.142 | 0.142–0.142 | n/a |
| GPU cardinalSurfaceFb | 12.314 | 12.314–12.314 | n/a |
| GPU computeLightVolume | 0.264 | 0.264–0.264 | n/a |
| GPU computeSunShadow | 0.029 | 0.029–0.029 | n/a |
| GPU computeVoxelAO | 0.016 | 0.016–0.016 | n/a |
| GPU computeVoxelAoPerAxis | 0.037 | 0.037–0.037 | n/a |
| GPU fbToScreen | 0.029 | 0.029–0.029 | n/a |
| GPU fogToTrixel | 0.015 | 0.015–0.015 | n/a |
| GPU guiToScreen | 0.092 | 0.092–0.092 | n/a |
| GPU lightingOverflow | 0.035 | 0.035–0.035 | n/a |
| GPU lightingToTrixel | 0.014 | 0.014–0.014 | n/a |
| GPU perAxisCellCompact | 0.079 | 0.079–0.079 | n/a |
| GPU perAxisSurfaceFb | 1.971 | 1.971–1.971 | n/a |
| GPU textToTrixel | 0.120 | 0.120–0.120 | n/a |
| GPU trixelToFb | 0.355 | 0.355–0.355 | n/a |
| GPU voxelCardinalElect | 0.578 | 0.578–0.578 | n/a |
| GPU voxelCardinalOcclusion | 1.233 | 1.233–1.233 | n/a |
| GPU voxelCompact | 0.206 | 0.206–0.206 | n/a |
| GPU voxelPerAxisFinalize | 0.556 | 0.556–0.556 | n/a |
| GPU voxelPerAxisOverflow | 2.377 | 2.377–2.377 | n/a |
| GPU voxelPerAxisStore | 0.302 | 0.302–0.302 | n/a |
| GPU voxelStage1 | 5.134 | 5.134–5.134 | n/a |
| GPU voxelStage2 | 0.560 | 0.560–0.560 | n/a |
| GPU voxelSunFaces | 3.445 | 3.445–3.445 | n/a |
| input_to_present mean | 17.199 | 17.199–17.199 | n/a |
| input_to_present p99 | 29.075 | 29.075–29.075 | n/a |
| cursor_to_present mean | 13.910 | 13.910–13.910 | n/a |
| cursor_to_present p99 | 18.083 | 18.083–18.083 | n/a |
| frame_start_to_submit mean | 3.498 | 3.498–3.498 | n/a |
| frame_start_to_submit p99 | 5.345 | 5.345–5.345 | n/a |
| submit_to_present mean | 10.459 | 10.459–10.459 | n/a |
| submit_to_present p99 | 13.176 | 13.176–13.176 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 12.032 | 13.868 | 14.536 | 17.097 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.70 | 0.70–0.70 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (358.800) | 103760 / 0 (296) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 9=72 10=148 11=2 12=1 13=2 | 0.0003 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 43.116 | 43.116–43.116 | 46 | 12917.0 |
| bufferStagedBytes | 485128.391 | 485128.391–485128.391 | 2129116 | 133555588.0 |
| bufferStagedGpuCopies | 43.116 | 43.116–43.116 | 46 | 12917.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 28.796 | 28.796–28.796 | 35 | 8605.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 5.929 | 5.929–5.929 | 6 | 1781.0 |
| draws | 10.907 | 10.907–10.907 | 11 | 3272.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 746.9 | 746.9–746.9 |
