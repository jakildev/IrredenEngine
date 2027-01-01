| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 12.640 | 12.640–12.640 | n/a |
| frame p95 | 13.970 | 13.970–13.970 | n/a |
| frame p99 | 14.390 | 14.390–14.390 | n/a |
| steady frame avg | 12.570 | 12.570–12.570 | n/a |
| steady frame p95 | 13.900 | 13.900–13.900 | n/a |
| steady frame p99 | 14.120 | 14.120–14.120 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.056 | 0.056–0.056 | n/a |
| frame split RENDER | 2.349 | 2.349–2.349 | n/a |
| frame split GPU | 11.156 | 11.156–11.156 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -0.925 | -0.925–-0.925 | n/a |
| GPU frame commandBufferSpans | 11.156 | 11.156–11.156 | n/a |
| GPU frame envelope | 11.156 | 11.156–11.156 | n/a |
| GPU exclusive stage sum | 29.355 | 29.355–29.355 | n/a |
| GPU bakeSunShadowMap | 0.122 | 0.122–0.122 | n/a |
| GPU buildLightOcclusionGrid | 0.022 | 0.022–0.022 | n/a |
| GPU canvasClear | 0.199 | 0.199–0.199 | n/a |
| GPU cardinalSurfaceFb | 10.251 | 10.251–10.251 | n/a |
| GPU computeLightVolume | 0.283 | 0.283–0.283 | n/a |
| GPU computeSunShadow | 0.033 | 0.033–0.033 | n/a |
| GPU computeVoxelAO | 0.054 | 0.054–0.054 | n/a |
| GPU fbToScreen | 0.031 | 0.031–0.031 | n/a |
| GPU fogToTrixel | 0.014 | 0.014–0.014 | n/a |
| GPU guiToScreen | 0.094 | 0.094–0.094 | n/a |
| GPU lightingToTrixel | 0.031 | 0.031–0.031 | n/a |
| GPU textToTrixel | 0.126 | 0.126–0.126 | n/a |
| GPU trixelToFb | 8.024 | 8.024–8.024 | n/a |
| GPU voxelCardinalElect | 0.557 | 0.557–0.557 | n/a |
| GPU voxelCardinalOcclusion | 1.169 | 1.169–1.169 | n/a |
| GPU voxelCompact | 0.267 | 0.267–0.267 | n/a |
| GPU voxelStage1 | 4.407 | 4.407–4.407 | n/a |
| GPU voxelStage2 | 0.516 | 0.516–0.516 | n/a |
| GPU voxelSunFaces | 3.157 | 3.157–3.157 | n/a |
| input_to_present mean | 16.898 | 16.898–16.898 | n/a |
| input_to_present p99 | 28.669 | 28.669–28.669 | n/a |
| cursor_to_present mean | 13.806 | 13.806–13.806 | n/a |
| cursor_to_present p99 | 15.992 | 15.992–15.992 | n/a |
| frame_start_to_submit mean | 2.517 | 2.517–2.517 | n/a |
| frame_start_to_submit p99 | 4.406 | 4.406–4.406 | n/a |
| submit_to_present mean | 11.427 | 11.427–11.427 | n/a |
| submit_to_present p99 | 12.351 | 12.351–12.351 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 12.574 | 13.904 | 14.125 | 14.909 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.80 | 0.80–0.80 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 71.11% (0-3) | 0=37 1=50 2=33 3=40 9=4 10=15 11=2 12=27 13=17 | 0.0005 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 7.511 | 7.511–7.511 | 8 | 2212.0 |
| bufferStagedBytes | 1946476.853 | 1946476.853–1946476.853 | 2128572 | 557128880.0 |
| bufferStagedGpuCopies | 7.511 | 7.511–7.511 | 8 | 2212.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 16.333 | 16.333–16.333 | 19 | 4812.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.858 | 3.858–3.858 | 4 | 1163.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 319.8 | 319.8–319.8 |
