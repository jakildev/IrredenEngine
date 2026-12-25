| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 21.600 | 21.600–21.600 | n/a |
| frame p95 | 25.690 | 25.690–25.690 | n/a |
| frame p99 | 42.980 | 42.980–42.980 | n/a |
| steady frame avg | 19.870 | 19.870–19.870 | n/a |
| steady frame p95 | 24.440 | 24.440–24.440 | n/a |
| steady frame p99 | 25.690 | 25.690–25.690 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 6.433 | 6.433–6.433 | n/a |
| frame split RENDER | 5.116 | 5.116–5.116 | n/a |
| frame split GPU | 8.477 | 8.477–8.477 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 1.571 | 1.571–1.571 | n/a |
| GPU frame commandBufferSpans | 8.477 | 8.477–8.477 | n/a |
| GPU frame envelope | 8.477 | 8.477–8.477 | n/a |
| GPU exclusive stage sum | 8.645 | 8.645–8.645 | n/a |
| GPU bakeSunShadowMap | 0.101 | 0.101–0.101 | n/a |
| GPU canvasClear | 0.108 | 0.108–0.108 | n/a |
| GPU computeLightVolume | 0.264 | 0.264–0.264 | n/a |
| GPU computeSunShadow | 0.028 | 0.028–0.028 | n/a |
| GPU computeVoxelAO | 0.014 | 0.014–0.014 | n/a |
| GPU computeVoxelAoPerAxis | 0.035 | 0.035–0.035 | n/a |
| GPU fbToScreen | 0.030 | 0.030–0.030 | n/a |
| GPU fogToTrixel | 0.012 | 0.012–0.012 | n/a |
| GPU guiToScreen | 0.096 | 0.096–0.096 | n/a |
| GPU lightingOverflow | 0.037 | 0.037–0.037 | n/a |
| GPU lightingToTrixel | 0.014 | 0.014–0.014 | n/a |
| GPU perAxisCellCompact | 0.165 | 0.165–0.165 | n/a |
| GPU perAxisSurfaceFb | 1.547 | 1.547–1.547 | n/a |
| GPU textToTrixel | 0.116 | 0.116–0.116 | n/a |
| GPU trixelToFb | 0.199 | 0.199–0.199 | n/a |
| GPU voxelCompact | 0.286 | 0.286–0.286 | n/a |
| GPU voxelPerAxisFinalize | 0.593 | 0.593–0.593 | n/a |
| GPU voxelPerAxisOverflow | 2.200 | 2.200–2.200 | n/a |
| GPU voxelPerAxisStore | 0.255 | 0.255–0.255 | n/a |
| GPU voxelSunFaces | 2.545 | 2.545–2.545 | n/a |
| input_to_present mean | 18.743 | 18.743–18.743 | n/a |
| input_to_present p99 | 20.105 | 20.105–20.105 | n/a |
| cursor_to_present mean | 13.798 | 13.798–13.798 | n/a |
| cursor_to_present p99 | 14.883 | 14.883–14.883 | n/a |
| frame_start_to_submit mean | 10.838 | 10.838–10.838 | n/a |
| frame_start_to_submit p99 | 16.477 | 16.477–16.477 | n/a |
| submit_to_present mean | 8.913 | 8.913–8.913 | n/a |
| submit_to_present p99 | 9.737 | 9.737–9.737 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 19.870 | 24.443 | 25.691 | 25.921 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.20 | 1.20–1.20 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 45.000 (0.000) | 52390 / 0 (299) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | 0.00% (0-3) | 4=39 5=49 6=42 7=54 8=41 | 0.0005 |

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
