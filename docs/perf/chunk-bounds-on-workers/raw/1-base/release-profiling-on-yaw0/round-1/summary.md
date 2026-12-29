| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 12.130 | 12.130–12.130 | n/a |
| frame p95 | 12.230 | 12.230–12.230 | n/a |
| frame p99 | 12.410 | 12.410–12.410 | n/a |
| steady frame avg | 12.170 | 12.170–12.170 | n/a |
| steady frame p95 | 12.240 | 12.240–12.240 | n/a |
| steady frame p99 | 12.410 | 12.410–12.410 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.014 | 0.014–0.014 | n/a |
| frame split RENDER | 2.087 | 2.087–2.087 | n/a |
| frame split GPU | 11.133 | 11.133–11.133 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -1.100 | -1.100–-1.100 | n/a |
| GPU frame commandBufferSpans | 11.133 | 11.133–11.133 | n/a |
| GPU frame envelope | 11.133 | 11.133–11.133 | n/a |
| GPU exclusive stage sum | 30.093 | 30.093–30.093 | n/a |
| GPU bakeSunShadowMap | 0.115 | 0.115–0.115 | n/a |
| GPU buildLightOcclusionGrid | 0.012 | 0.012–0.012 | n/a |
| GPU canvasClear | 0.125 | 0.125–0.125 | n/a |
| GPU cardinalSurfaceFb | 10.577 | 10.577–10.577 | n/a |
| GPU computeLightVolume | 0.282 | 0.282–0.282 | n/a |
| GPU computeSunShadow | 0.041 | 0.041–0.041 | n/a |
| GPU computeVoxelAO | 0.059 | 0.059–0.059 | n/a |
| GPU fbToScreen | 0.033 | 0.033–0.033 | n/a |
| GPU fogToTrixel | 0.012 | 0.012–0.012 | n/a |
| GPU guiToScreen | 0.095 | 0.095–0.095 | n/a |
| GPU lightingToTrixel | 0.032 | 0.032–0.032 | n/a |
| GPU textToTrixel | 0.103 | 0.103–0.103 | n/a |
| GPU trixelToFb | 8.598 | 8.598–8.598 | n/a |
| GPU voxelCardinalElect | 0.558 | 0.558–0.558 | n/a |
| GPU voxelCardinalOcclusion | 1.167 | 1.167–1.167 | n/a |
| GPU voxelCompact | 0.191 | 0.191–0.191 | n/a |
| GPU voxelStage1 | 4.407 | 4.407–4.407 | n/a |
| GPU voxelStage2 | 0.550 | 0.550–0.550 | n/a |
| GPU voxelSunFaces | 3.137 | 3.137–3.137 | n/a |
| input_to_present mean | 16.613 | 16.613–16.613 | n/a |
| input_to_present p99 | 25.525 | 25.525–25.525 | n/a |
| cursor_to_present mean | 13.299 | 13.299–13.299 | n/a |
| cursor_to_present p99 | 13.670 | 13.670–13.670 | n/a |
| frame_start_to_submit mean | 2.128 | 2.128–2.128 | n/a |
| frame_start_to_submit p99 | 2.357 | 2.357–2.357 | n/a |
| submit_to_present mean | 11.206 | 11.206–11.206 | n/a |
| submit_to_present p99 | 11.551 | 11.551–11.551 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 12.167 | 12.238 | 12.405 | 12.623 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.70 | 0.70–0.70 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 9=60 10=137 11=28 | 0.0001 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 5.000 | 5.000–5.000 | 8 | 1503.0 |
| bufferStagedBytes | 15776.000 | 15776.000–15776.000 | 2128572 | 6845596.0 |
| bufferStagedGpuCopies | 5.000 | 5.000–5.000 | 8 | 1503.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 13.000 | 13.000–13.000 | 19 | 3906.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 4.000 | 4.000–4.000 | 4 | 1199.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 319.8 | 319.8–319.8 |
