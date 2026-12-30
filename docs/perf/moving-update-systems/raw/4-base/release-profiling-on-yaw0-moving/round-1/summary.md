| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 38.310 | 38.310–38.310 | n/a |
| frame p95 | 86.470 | 86.470–86.470 | n/a |
| frame p99 | 111.400 | 111.400–111.400 | n/a |
| steady frame avg | 39.970 | 39.970–39.970 | n/a |
| steady frame p95 | 88.600 | 88.600–88.600 | n/a |
| steady frame p99 | 108.010 | 108.010–108.010 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 18.964 | 18.964–18.964 | n/a |
| frame split RENDER | 6.131 | 6.131–6.131 | n/a |
| frame split GPU | 11.729 | 11.729–11.729 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 1.485 | 1.485–1.485 | n/a |
| GPU frame commandBufferSpans | 11.729 | 11.729–11.729 | n/a |
| GPU frame envelope | 11.729 | 11.729–11.729 | n/a |
| GPU exclusive stage sum | 32.244 | 32.244–32.244 | n/a |
| GPU bakeSunShadowMap | 0.127 | 0.127–0.127 | n/a |
| GPU canvasClear | 0.147 | 0.147–0.147 | n/a |
| GPU cardinalSurfaceFb | 11.461 | 11.461–11.461 | n/a |
| GPU computeLightVolume | 0.297 | 0.297–0.297 | n/a |
| GPU computeSunShadow | 0.034 | 0.034–0.034 | n/a |
| GPU computeVoxelAO | 0.056 | 0.056–0.056 | n/a |
| GPU fbToScreen | 0.034 | 0.034–0.034 | n/a |
| GPU fogToTrixel | 0.019 | 0.019–0.019 | n/a |
| GPU guiToScreen | 0.099 | 0.099–0.099 | n/a |
| GPU lightingToTrixel | 0.036 | 0.036–0.036 | n/a |
| GPU textToTrixel | 0.117 | 0.117–0.117 | n/a |
| GPU trixelToFb | 9.386 | 9.386–9.386 | n/a |
| GPU voxelCardinalElect | 0.598 | 0.598–0.598 | n/a |
| GPU voxelCardinalOcclusion | 1.195 | 1.195–1.195 | n/a |
| GPU voxelCompact | 0.189 | 0.189–0.189 | n/a |
| GPU voxelStage1 | 4.638 | 4.638–4.638 | n/a |
| GPU voxelStage2 | 0.560 | 0.560–0.560 | n/a |
| GPU voxelSunFaces | 3.250 | 3.250–3.250 | n/a |
| input_to_present mean | 27.054 | 27.054–27.054 | n/a |
| input_to_present p99 | 53.341 | 53.341–53.341 | n/a |
| cursor_to_present mean | 18.667 | 18.667–18.667 | n/a |
| cursor_to_present p99 | 25.239 | 25.239–25.239 | n/a |
| frame_start_to_submit mean | 27.485 | 27.485–27.485 | n/a |
| frame_start_to_submit p99 | 93.843 | 93.843–93.843 | n/a |
| submit_to_present mean | 12.357 | 12.357–12.357 | n/a |
| submit_to_present p99 | 14.931 | 14.931–14.931 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 39.974 | 88.601 | 108.013 | 114.952 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 2.30 | 2.30–2.30 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | 0.00% (0-3) | 4=19 5=12 6=14 7=7 8=21 9=25 10=46 11=19 12=30 13=32 | 0.0006 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 3 | 5.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 41943040 | 62914560.0 |
| bufferStagedPatches | 6.000 | 6.000–6.000 | 9 | 1803.0 |
| bufferStagedBytes | 15997154.204 | 15997154.204–15997154.204 | 36140776 | 4819820024.0 |
| bufferStagedGpuCopies | 9.400 | 9.400–9.400 | 12 | 2670.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 13.000 | 13.000–13.000 | 13 | 3900.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 335.8 | 335.8–335.8 |
