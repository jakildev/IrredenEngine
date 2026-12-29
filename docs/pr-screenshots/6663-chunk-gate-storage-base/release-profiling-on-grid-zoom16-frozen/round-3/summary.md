| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 8.430 | 8.430–8.430 | n/a |
| frame p95 | 9.510 | 9.510–9.510 | n/a |
| frame p99 | 10.340 | 10.340–10.340 | n/a |
| steady frame avg | 8.470 | 8.470–8.470 | n/a |
| steady frame p95 | 9.510 | 9.510–9.510 | n/a |
| steady frame p99 | 10.340 | 10.340–10.340 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.017 | 0.017–0.017 | n/a |
| frame split RENDER | 1.082 | 1.082–1.082 | n/a |
| frame split GPU | 6.509 | 6.509–6.509 | n/a |
| frame split Pacing | 3.930 | 3.930–3.930 | n/a |
| frame split Remainder | -3.106 | -3.106–-3.106 | n/a |
| GPU frame commandBufferSpans | 6.509 | 6.509–6.509 | n/a |
| GPU frame envelope | 6.509 | 6.509–6.509 | n/a |
| GPU exclusive stage sum | 6.602 | 6.602–6.602 | n/a |
| GPU bakeSunShadowMap | 0.003 | 0.003–0.003 | n/a |
| GPU buildLightOcclusionGrid | 0.025 | 0.025–0.025 | n/a |
| GPU canvasClear | 0.161 | 0.161–0.161 | n/a |
| GPU computeLightVolume | 0.364 | 0.364–0.364 | n/a |
| GPU computeSunShadow | 0.024 | 0.024–0.024 | n/a |
| GPU computeVoxelAO | 0.016 | 0.016–0.016 | n/a |
| GPU computeVoxelAoPerAxis | 0.046 | 0.046–0.046 | n/a |
| GPU fbToScreen | 0.046 | 0.046–0.046 | n/a |
| GPU fogToTrixel | 0.015 | 0.015–0.015 | n/a |
| GPU guiToScreen | 0.156 | 0.156–0.156 | n/a |
| GPU lightingOverflow | 0.034 | 0.034–0.034 | n/a |
| GPU lightingToTrixel | 0.018 | 0.018–0.018 | n/a |
| GPU perAxisCellCompact | 0.084 | 0.084–0.084 | n/a |
| GPU perAxisSurfaceFb | 0.357 | 0.357–0.357 | n/a |
| GPU textToTrixel | 0.122 | 0.122–0.122 | n/a |
| GPU trixelToFb | 0.241 | 0.241–0.241 | n/a |
| GPU voxelCompact | 0.145 | 0.145–0.145 | n/a |
| GPU voxelPerAxisFinalize | 0.147 | 0.147–0.147 | n/a |
| GPU voxelPerAxisOverflow | 0.929 | 0.929–0.929 | n/a |
| GPU voxelPerAxisStore | 0.122 | 0.122–0.122 | n/a |
| GPU voxelSunFaces | 3.548 | 3.548–3.548 | n/a |
| input_to_present mean | 12.158 | 12.158–12.158 | n/a |
| input_to_present p99 | 19.978 | 19.978–19.978 | n/a |
| cursor_to_present mean | 8.011 | 8.011–8.011 | n/a |
| cursor_to_present p99 | 10.198 | 10.198–10.198 | n/a |
| frame_start_to_submit mean | 1.240 | 1.240–1.240 | n/a |
| frame_start_to_submit p99 | 3.242 | 3.242–3.242 | n/a |
| submit_to_present mean | 6.823 | 6.823–6.823 | n/a |
| submit_to_present p99 | 7.456 | 7.456–7.456 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 15 of each run excluded | 45 | 8.468 | 9.508 | 10.337 | 10.337 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.50 | 0.50–0.50 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 60 / 60 | 0 | 60 | 45.000 (0.000) | 5135 / 0 (60) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 45 / 45 | 1 | 22.22% (0-3) | 0=3 1=2 2=4 3=1 4=7 5=6 6=11 7=5 8=6 | 0.0003 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 40.333 | 40.333–40.333 | 43 | 2415.0 |
| bufferStagedBytes | 296936.267 | 296936.267–296936.267 | 2129068 | 13606212.0 |
| bufferStagedGpuCopies | 40.333 | 40.333–40.333 | 43 | 2415.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 28.333 | 28.333–28.333 | 33 | 1695.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 6.000 | 6.000–6.000 | 6 | 360.0 |
| draws | 11.000 | 11.000–11.000 | 11 | 660.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 734.9 | 734.9–734.9 |
