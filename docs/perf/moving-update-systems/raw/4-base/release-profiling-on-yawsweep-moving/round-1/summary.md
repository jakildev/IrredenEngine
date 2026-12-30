| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 17.130 | 17.130–17.130 | n/a |
| frame p95 | 23.290 | 23.290–23.290 | n/a |
| frame p99 | 41.520 | 41.520–41.520 | n/a |
| steady frame avg | 14.710 | 14.710–14.710 | n/a |
| steady frame p95 | 16.010 | 16.010–16.010 | n/a |
| steady frame p99 | 16.130 | 16.130–16.130 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 4.620 | 4.620–4.620 | n/a |
| frame split RENDER | 5.026 | 5.026–5.026 | n/a |
| frame split GPU | 10.113 | 10.113–10.113 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -2.627 | -2.627–-2.627 | n/a |
| GPU frame commandBufferSpans | 10.113 | 10.113–10.113 | n/a |
| GPU frame envelope | 10.113 | 10.113–10.113 | n/a |
| GPU exclusive stage sum | 34.609 | 34.609–34.609 | n/a |
| GPU bakeSunShadowMap | 0.114 | 0.114–0.114 | n/a |
| GPU buildLightOcclusionGrid | 0.027 | 0.027–0.027 | n/a |
| GPU canvasClear | 0.142 | 0.142–0.142 | n/a |
| GPU cardinalSurfaceFb | 14.361 | 14.361–14.361 | n/a |
| GPU computeLightVolume | 0.286 | 0.286–0.286 | n/a |
| GPU computeSunShadow | 0.034 | 0.034–0.034 | n/a |
| GPU computeVoxelAO | 0.018 | 0.018–0.018 | n/a |
| GPU computeVoxelAoPerAxis | 0.042 | 0.042–0.042 | n/a |
| GPU fbToScreen | 0.031 | 0.031–0.031 | n/a |
| GPU fogToTrixel | 0.013 | 0.013–0.013 | n/a |
| GPU guiToScreen | 0.096 | 0.096–0.096 | n/a |
| GPU lightingOverflow | 0.038 | 0.038–0.038 | n/a |
| GPU lightingToTrixel | 0.015 | 0.015–0.015 | n/a |
| GPU perAxisCellCompact | 0.103 | 0.103–0.103 | n/a |
| GPU perAxisSurfaceFb | 1.744 | 1.744–1.744 | n/a |
| GPU textToTrixel | 0.124 | 0.124–0.124 | n/a |
| GPU trixelToFb | 0.411 | 0.411–0.411 | n/a |
| GPU voxelCardinalElect | 0.801 | 0.801–0.801 | n/a |
| GPU voxelCardinalOcclusion | 1.530 | 1.530–1.530 | n/a |
| GPU voxelCompact | 0.279 | 0.279–0.279 | n/a |
| GPU voxelPerAxisFinalize | 0.568 | 0.568–0.568 | n/a |
| GPU voxelPerAxisOverflow | 2.407 | 2.407–2.407 | n/a |
| GPU voxelPerAxisStore | 0.273 | 0.273–0.273 | n/a |
| GPU voxelStage1 | 6.811 | 6.811–6.811 | n/a |
| GPU voxelStage2 | 0.726 | 0.726–0.726 | n/a |
| GPU voxelSunFaces | 3.615 | 3.615–3.615 | n/a |
| input_to_present mean | 21.403 | 21.403–21.403 | n/a |
| input_to_present p99 | 31.087 | 31.087–31.087 | n/a |
| cursor_to_present mean | 15.516 | 15.516–15.516 | n/a |
| cursor_to_present p99 | 17.971 | 17.971–17.971 | n/a |
| frame_start_to_submit mean | 9.104 | 9.104–9.104 | n/a |
| frame_start_to_submit p99 | 10.583 | 10.583–10.583 | n/a |
| submit_to_present mean | 10.621 | 10.621–10.621 | n/a |
| submit_to_present p99 | 12.738 | 12.738–12.738 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 14.705 | 16.011 | 16.134 | 16.331 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.00 | 1.00–1.00 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (358.800) | 99662 / 0 (295) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 4=9 5=33 6=25 7=18 8=24 9=27 10=22 11=18 12=23 13=26 | 0.0013 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 3 | 6.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 41943040 | 67108864.0 |
| bufferStagedPatches | 43.836 | 43.836–43.836 | 47 | 13131.0 |
| bufferStagedBytes | 16167318.382 | 16167318.382–16167318.382 | 36140776 | 4838940336.0 |
| bufferStagedGpuCopies | 45.027 | 45.027–45.027 | 62 | 13666.0 |
| bufferStagedIndexBytes | 444352.284 | 444352.284–444352.284 | 3916032 | 211468544.0 |
| bufferFullReplacements | 28.498 | 28.498–28.498 | 35 | 8501.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 5.907 | 5.907–5.907 | 6 | 1777.0 |
| draws | 10.907 | 10.907–10.907 | 11 | 3272.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 766.9 | 766.9–766.9 |
