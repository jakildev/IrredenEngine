| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 12.520 | 12.520–12.520 | n/a |
| frame p95 | 12.790 | 12.790–12.790 | n/a |
| frame p99 | 12.880 | 12.880–12.880 | n/a |
| steady frame avg | 12.570 | 12.570–12.570 | n/a |
| steady frame p95 | 12.800 | 12.800–12.800 | n/a |
| steady frame p99 | 12.880 | 12.880–12.880 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.014 | 0.014–0.014 | n/a |
| frame split RENDER | 2.872 | 2.872–2.872 | n/a |
| frame split GPU | 11.140 | 11.140–11.140 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -1.511 | -1.511–-1.511 | n/a |
| GPU frame commandBufferSpans | 11.140 | 11.140–11.140 | n/a |
| GPU frame envelope | 11.140 | 11.140–11.140 | n/a |
| GPU exclusive stage sum | 30.067 | 30.067–30.067 | n/a |
| GPU bakeSunShadowMap | 0.114 | 0.114–0.114 | n/a |
| GPU buildLightOcclusionGrid | 0.010 | 0.010–0.010 | n/a |
| GPU canvasClear | 0.126 | 0.126–0.126 | n/a |
| GPU cardinalSurfaceFb | 10.555 | 10.555–10.555 | n/a |
| GPU computeLightVolume | 0.276 | 0.276–0.276 | n/a |
| GPU computeSunShadow | 0.039 | 0.039–0.039 | n/a |
| GPU computeVoxelAO | 0.059 | 0.059–0.059 | n/a |
| GPU fbToScreen | 0.032 | 0.032–0.032 | n/a |
| GPU fogToTrixel | 0.013 | 0.013–0.013 | n/a |
| GPU guiToScreen | 0.096 | 0.096–0.096 | n/a |
| GPU lightingToTrixel | 0.033 | 0.033–0.033 | n/a |
| GPU textToTrixel | 0.104 | 0.104–0.104 | n/a |
| GPU trixelToFb | 8.589 | 8.589–8.589 | n/a |
| GPU voxelCardinalElect | 0.556 | 0.556–0.556 | n/a |
| GPU voxelCardinalOcclusion | 1.167 | 1.167–1.167 | n/a |
| GPU voxelCompact | 0.190 | 0.190–0.190 | n/a |
| GPU voxelStage1 | 4.415 | 4.415–4.415 | n/a |
| GPU voxelStage2 | 0.547 | 0.547–0.547 | n/a |
| GPU voxelSunFaces | 3.145 | 3.145–3.145 | n/a |
| input_to_present mean | 17.289 | 17.289–17.289 | n/a |
| input_to_present p99 | 27.100 | 27.100–27.100 | n/a |
| cursor_to_present mean | 14.142 | 14.142–14.142 | n/a |
| cursor_to_present p99 | 15.046 | 15.046–15.046 | n/a |
| frame_start_to_submit mean | 2.923 | 2.923–2.923 | n/a |
| frame_start_to_submit p99 | 3.249 | 3.249–3.249 | n/a |
| submit_to_present mean | 11.250 | 11.250–11.250 | n/a |
| submit_to_present p99 | 11.964 | 11.964–11.964 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 12.574 | 12.803 | 12.885 | 13.017 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.80 | 0.80–0.80 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 10=125 12=100 | 0.0001 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 5.036 | 5.036–5.036 | 7 | 1510.0 |
| bufferStagedBytes | 53058.987 | 53058.987–53058.987 | 2112944 | 15218640.0 |
| bufferStagedGpuCopies | 5.036 | 5.036–5.036 | 7 | 1510.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 13.009 | 13.009–13.009 | 15 | 3902.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 319.8 | 319.8–319.8 |
