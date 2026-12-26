| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 39.900 | 39.900–39.900 | n/a |
| frame p95 | 46.270 | 46.270–46.270 | n/a |
| frame p99 | 349.940 | 349.940–349.940 | n/a |
| steady frame avg | 32.490 | 32.490–32.490 | n/a |
| steady frame p95 | 41.780 | 41.780–41.780 | n/a |
| steady frame p99 | 42.430 | 42.430–42.430 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 10.704 | 10.704–10.704 | n/a |
| frame split RENDER | 7.056 | 7.056–7.056 | n/a |
| frame split GPU | 20.647 | 20.647–20.647 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 1.489 | 1.489–1.489 | n/a |
| GPU frame commandBufferSpans | 20.647 | 20.647–20.647 | n/a |
| GPU frame envelope | 20.647 | 20.647–20.647 | n/a |
| GPU exclusive stage sum | 23.071 | 23.071–23.071 | n/a |
| GPU bakeSunShadowMap | 2.227 | 2.227–2.227 | n/a |
| GPU buildLightOcclusionGrid | 0.021 | 0.021–0.021 | n/a |
| GPU canvasClear | 0.143 | 0.143–0.143 | n/a |
| GPU computeLightVolume | 0.509 | 0.509–0.509 | n/a |
| GPU computeSunShadow | 0.032 | 0.032–0.032 | n/a |
| GPU computeVoxelAO | 0.015 | 0.015–0.015 | n/a |
| GPU computeVoxelAoPerAxis | 0.238 | 0.238–0.238 | n/a |
| GPU fbToScreen | 0.029 | 0.029–0.029 | n/a |
| GPU fogToTrixel | 0.016 | 0.016–0.016 | n/a |
| GPU guiToScreen | 0.093 | 0.093–0.093 | n/a |
| GPU lightingOverflow | 0.045 | 0.045–0.045 | n/a |
| GPU lightingToTrixel | 0.014 | 0.014–0.014 | n/a |
| GPU perAxisCellCompact | 0.080 | 0.080–0.080 | n/a |
| GPU perAxisSurfaceFb | 11.720 | 11.720–11.720 | n/a |
| GPU textToTrixel | 0.125 | 0.125–0.125 | n/a |
| GPU trixelToFb | 2.234 | 2.234–2.234 | n/a |
| GPU voxelCompact | 0.264 | 0.264–0.264 | n/a |
| GPU voxelPerAxisFinalize | 0.205 | 0.205–0.205 | n/a |
| GPU voxelPerAxisOverflow | 0.623 | 0.623–0.623 | n/a |
| GPU voxelPerAxisStore | 0.247 | 0.247–0.247 | n/a |
| GPU voxelSunFaces | 4.190 | 4.190–4.190 | n/a |
| input_to_present mean | 31.602 | 31.602–31.602 | n/a |
| input_to_present p99 | 34.971 | 34.971–34.971 | n/a |
| cursor_to_present mean | 26.742 | 26.742–26.742 | n/a |
| cursor_to_present p99 | 29.856 | 29.856–29.856 | n/a |
| frame_start_to_submit mean | 15.642 | 15.642–15.642 | n/a |
| frame_start_to_submit p99 | 21.799 | 21.799–21.799 | n/a |
| submit_to_present mean | 20.744 | 20.744–20.744 | n/a |
| submit_to_present p99 | 23.992 | 23.992–23.992 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 15 of each run excluded | 45 | 32.488 | 41.781 | 42.432 | 42.432 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 2.20 | 2.20–2.20 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 60 / 60 | 0 | 60 | 45.000 (0.000) | 14024 / 0 (59) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 45 / 45 | 1 | 0.00% (0-3) | 5=2 6=1 7=3 8=1 9=6 10=7 11=8 12=6 13=11 | 0.0005 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 3 | 5.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 41943040 | 62914560.0 |
| bufferStagedPatches | 44.267 | 44.267–44.267 | 47 | 2658.0 |
| bufferStagedBytes | 16204124.089 | 16204124.089–16204124.089 | 36141320 | 991668180.0 |
| bufferStagedGpuCopies | 44.267 | 44.267–44.267 | 47 | 2658.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 28.467 | 28.467–28.467 | 35 | 1707.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 5.978 | 5.978–5.978 | 6 | 358.0 |
| draws | 11.000 | 11.000–11.000 | 11 | 660.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 968.4 | 968.4–968.4 |
