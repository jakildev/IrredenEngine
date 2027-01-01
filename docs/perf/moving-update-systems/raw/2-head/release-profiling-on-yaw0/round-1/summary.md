| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 13.920 | 13.920–13.920 | n/a |
| frame p95 | 14.600 | 14.600–14.600 | n/a |
| frame p99 | 15.040 | 15.040–15.040 | n/a |
| steady frame avg | 13.940 | 13.940–13.940 | n/a |
| steady frame p95 | 14.600 | 14.600–14.600 | n/a |
| steady frame p99 | 15.040 | 15.040–15.040 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.026 | 0.026–0.026 | n/a |
| frame split RENDER | 4.839 | 4.839–4.839 | n/a |
| frame split GPU | 11.267 | 11.267–11.267 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -2.216 | -2.216–-2.216 | n/a |
| GPU frame commandBufferSpans | 11.267 | 11.267–11.267 | n/a |
| GPU frame envelope | 11.267 | 11.267–11.267 | n/a |
| GPU exclusive stage sum | 30.589 | 30.589–30.589 | n/a |
| GPU bakeSunShadowMap | 0.115 | 0.115–0.115 | n/a |
| GPU canvasClear | 0.217 | 0.217–0.217 | n/a |
| GPU cardinalSurfaceFb | 10.727 | 10.727–10.727 | n/a |
| GPU computeLightVolume | 0.277 | 0.277–0.277 | n/a |
| GPU computeSunShadow | 0.030 | 0.030–0.030 | n/a |
| GPU computeVoxelAO | 0.059 | 0.059–0.059 | n/a |
| GPU fbToScreen | 0.030 | 0.030–0.030 | n/a |
| GPU fogToTrixel | 0.012 | 0.012–0.012 | n/a |
| GPU guiToScreen | 0.095 | 0.095–0.095 | n/a |
| GPU lightingToTrixel | 0.035 | 0.035–0.035 | n/a |
| GPU textToTrixel | 0.100 | 0.100–0.100 | n/a |
| GPU trixelToFb | 8.762 | 8.762–8.762 | n/a |
| GPU voxelCardinalElect | 0.556 | 0.556–0.556 | n/a |
| GPU voxelCardinalOcclusion | 1.169 | 1.169–1.169 | n/a |
| GPU voxelCompact | 0.256 | 0.256–0.256 | n/a |
| GPU voxelStage1 | 4.404 | 4.404–4.404 | n/a |
| GPU voxelStage2 | 0.555 | 0.555–0.555 | n/a |
| GPU voxelSunFaces | 3.190 | 3.190–3.190 | n/a |
| input_to_present mean | 18.881 | 18.881–18.881 | n/a |
| input_to_present p99 | 31.640 | 31.640–31.640 | n/a |
| cursor_to_present mean | 16.581 | 16.581–16.581 | n/a |
| cursor_to_present p99 | 17.751 | 17.751–17.751 | n/a |
| frame_start_to_submit mean | 4.896 | 4.896–4.896 | n/a |
| frame_start_to_submit p99 | 5.894 | 5.894–5.894 | n/a |
| submit_to_present mean | 11.739 | 11.739–11.739 | n/a |
| submit_to_present p99 | 12.315 | 12.315–12.315 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 13.938 | 14.595 | 15.040 | 17.240 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.80 | 0.80–0.80 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.44% (0-3) | 3=1 9=208 10=13 12=2 13=1 | 0.0001 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 5.000 | 5.000–5.000 | 5 | 1500.0 |
| bufferStagedBytes | 15776.000 | 15776.000–15776.000 | 15776 | 4732800.0 |
| bufferStagedGpuCopies | 5.000 | 5.000–5.000 | 5 | 1500.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 13.000 | 13.000–13.000 | 13 | 3900.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 319.8 | 319.8–319.8 |
