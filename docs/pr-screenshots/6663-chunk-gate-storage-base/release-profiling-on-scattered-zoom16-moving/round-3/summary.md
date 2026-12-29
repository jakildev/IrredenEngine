| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 20.140 | 20.140–20.140 | n/a |
| frame p95 | 24.600 | 24.600–24.600 | n/a |
| frame p99 | 323.250 | 323.250–323.250 | n/a |
| steady frame avg | 13.700 | 13.700–13.700 | n/a |
| steady frame p95 | 14.690 | 14.690–14.690 | n/a |
| steady frame p99 | 15.300 | 15.300–15.300 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 4.133 | 4.133–4.133 | n/a |
| frame split RENDER | 5.344 | 5.344–5.344 | n/a |
| frame split GPU | 6.365 | 6.365–6.365 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 4.295 | 4.295–4.295 | n/a |
| GPU frame commandBufferSpans | 6.365 | 6.365–6.365 | n/a |
| GPU frame envelope | 6.365 | 6.365–6.365 | n/a |
| GPU exclusive stage sum | 6.074 | 6.074–6.074 | n/a |
| GPU bakeSunShadowMap | 0.004 | 0.004–0.004 | n/a |
| GPU canvasClear | 0.129 | 0.129–0.129 | n/a |
| GPU computeLightVolume | 0.275 | 0.275–0.275 | n/a |
| GPU computeSunShadow | 0.013 | 0.013–0.013 | n/a |
| GPU computeVoxelAO | 0.015 | 0.015–0.015 | n/a |
| GPU computeVoxelAoPerAxis | 0.034 | 0.034–0.034 | n/a |
| GPU fbToScreen | 0.032 | 0.032–0.032 | n/a |
| GPU fogToTrixel | 0.011 | 0.011–0.011 | n/a |
| GPU guiToScreen | 0.104 | 0.104–0.104 | n/a |
| GPU lightingOverflow | 0.025 | 0.025–0.025 | n/a |
| GPU lightingToTrixel | 0.015 | 0.015–0.015 | n/a |
| GPU perAxisCellCompact | 0.078 | 0.078–0.078 | n/a |
| GPU perAxisSurfaceFb | 0.263 | 0.263–0.263 | n/a |
| GPU textToTrixel | 0.112 | 0.112–0.112 | n/a |
| GPU trixelToFb | 0.142 | 0.142–0.142 | n/a |
| GPU voxelCompact | 0.245 | 0.245–0.245 | n/a |
| GPU voxelPerAxisFinalize | 0.206 | 0.206–0.206 | n/a |
| GPU voxelPerAxisOverflow | 0.647 | 0.647–0.647 | n/a |
| GPU voxelPerAxisStore | 0.224 | 0.224–0.224 | n/a |
| GPU voxelSunFaces | 3.500 | 3.500–3.500 | n/a |
| input_to_present mean | 16.110 | 16.110–16.110 | n/a |
| input_to_present p99 | 25.079 | 25.079–25.079 | n/a |
| cursor_to_present mean | 10.373 | 10.373–10.373 | n/a |
| cursor_to_present p99 | 11.268 | 11.268–11.268 | n/a |
| frame_start_to_submit mean | 7.467 | 7.467–7.467 | n/a |
| frame_start_to_submit p99 | 8.451 | 8.451–8.451 | n/a |
| submit_to_present mean | 6.125 | 6.125–6.125 | n/a |
| submit_to_present p99 | 7.104 | 7.104–7.104 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 15 of each run excluded | 45 | 13.701 | 14.693 | 15.300 | 15.300 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.00 | 1.00–1.00 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 60 / 60 | 0 | 60 | 45.000 (0.000) | 11889 / 0 (59) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 45 / 45 | 0 | 0.00% (0-3) | 9=13 10=6 11=7 12=10 13=9 | 0.0011 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 3 | 5.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 41943040 | 62914560.0 |
| bufferStagedPatches | 44.000 | 44.000–44.000 | 47 | 2643.0 |
| bufferStagedBytes | 16016320.000 | 16016320.000–16016320.000 | 36141320 | 981104200.0 |
| bufferStagedGpuCopies | 44.000 | 44.000–44.000 | 47 | 2643.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 28.000 | 28.000–28.000 | 28 | 1679.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 6.000 | 6.000–6.000 | 6 | 360.0 |
| draws | 11.000 | 11.000–11.000 | 11 | 660.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 750.9 | 750.9–750.9 |
