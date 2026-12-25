| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 27.130 | 27.130–27.130 | n/a |
| frame p95 | 32.650 | 32.650–32.650 | n/a |
| frame p99 | 42.990 | 42.990–42.990 | n/a |
| steady frame avg | 26.310 | 26.310–26.310 | n/a |
| steady frame p95 | 32.650 | 32.650–32.650 | n/a |
| steady frame p99 | 35.620 | 35.620–35.620 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 10.627 | 10.627–10.627 | n/a |
| frame split RENDER | 6.038 | 6.038–6.038 | n/a |
| frame split GPU | 8.913 | 8.913–8.913 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 1.556 | 1.556–1.556 | n/a |
| GPU frame commandBufferSpans | 8.913 | 8.913–8.913 | n/a |
| GPU frame envelope | 8.913 | 8.913–8.913 | n/a |
| GPU exclusive stage sum | 9.092 | 9.092–9.092 | n/a |
| GPU bakeSunShadowMap | 0.108 | 0.108–0.108 | n/a |
| GPU canvasClear | 0.119 | 0.119–0.119 | n/a |
| GPU computeLightVolume | 0.277 | 0.277–0.277 | n/a |
| GPU computeSunShadow | 0.029 | 0.029–0.029 | n/a |
| GPU computeVoxelAO | 0.014 | 0.014–0.014 | n/a |
| GPU computeVoxelAoPerAxis | 0.037 | 0.037–0.037 | n/a |
| GPU fbToScreen | 0.043 | 0.043–0.043 | n/a |
| GPU fogToTrixel | 0.012 | 0.012–0.012 | n/a |
| GPU guiToScreen | 0.118 | 0.118–0.118 | n/a |
| GPU lightingOverflow | 0.037 | 0.037–0.037 | n/a |
| GPU lightingToTrixel | 0.014 | 0.014–0.014 | n/a |
| GPU perAxisCellCompact | 0.171 | 0.171–0.171 | n/a |
| GPU perAxisSurfaceFb | 1.675 | 1.675–1.675 | n/a |
| GPU textToTrixel | 0.117 | 0.117–0.117 | n/a |
| GPU trixelToFb | 0.202 | 0.202–0.202 | n/a |
| GPU voxelCompact | 0.308 | 0.308–0.308 | n/a |
| GPU voxelPerAxisFinalize | 0.603 | 0.603–0.603 | n/a |
| GPU voxelPerAxisOverflow | 2.266 | 2.266–2.266 | n/a |
| GPU voxelPerAxisStore | 0.265 | 0.265–0.265 | n/a |
| GPU voxelSunFaces | 2.675 | 2.675–2.675 | n/a |
| input_to_present mean | 22.052 | 22.052–22.052 | n/a |
| input_to_present p99 | 26.150 | 26.150–26.150 | n/a |
| cursor_to_present mean | 15.245 | 15.245–15.245 | n/a |
| cursor_to_present p99 | 17.466 | 17.466–17.466 | n/a |
| frame_start_to_submit mean | 16.845 | 16.845–16.845 | n/a |
| frame_start_to_submit p99 | 25.204 | 25.204–25.204 | n/a |
| submit_to_present mean | 9.346 | 9.346–9.346 | n/a |
| submit_to_present p99 | 11.139 | 11.139–11.139 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 26.308 | 32.647 | 35.619 | 37.033 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.60 | 1.60–1.60 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 45.000 (0.000) | 52390 / 0 (299) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | 0.00% (0-3) | 4=42 5=50 6=53 7=42 8=38 | 0.0003 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 3 | 5.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 41943040 | 62914560.0 |
| bufferStagedPatches | 44.000 | 44.000–44.000 | 47 | 13203.0 |
| bufferStagedBytes | 15070144.000 | 15070144.000–15070144.000 | 36141320 | 4542114376.0 |
| bufferStagedGpuCopies | 44.000 | 44.000–44.000 | 47 | 13203.0 |
| bufferStagedIndexBytes | 3763456.000 | 3763456.000–3763456.000 | 3763456 | 1125273344.0 |
| bufferFullReplacements | 28.000 | 28.000–28.000 | 28 | 8399.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 6.000 | 6.000–6.000 | 6 | 1800.0 |
| draws | 11.000 | 11.000–11.000 | 11 | 3300.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 757.4 | 757.4–757.4 |
