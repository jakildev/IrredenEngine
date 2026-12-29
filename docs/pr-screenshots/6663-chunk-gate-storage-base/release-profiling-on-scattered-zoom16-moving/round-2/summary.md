| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 20.140 | 20.140–20.140 | n/a |
| frame p95 | 21.610 | 21.610–21.610 | n/a |
| frame p99 | 310.170 | 310.170–310.170 | n/a |
| steady frame avg | 13.770 | 13.770–13.770 | n/a |
| steady frame p95 | 15.260 | 15.260–15.260 | n/a |
| steady frame p99 | 15.800 | 15.800–15.800 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 4.148 | 4.148–4.148 | n/a |
| frame split RENDER | 5.267 | 5.267–5.267 | n/a |
| frame split GPU | 6.652 | 6.652–6.652 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 4.078 | 4.078–4.078 | n/a |
| GPU frame commandBufferSpans | 6.652 | 6.652–6.652 | n/a |
| GPU frame envelope | 6.652 | 6.652–6.652 | n/a |
| GPU exclusive stage sum | 6.447 | 6.447–6.447 | n/a |
| GPU bakeSunShadowMap | 0.004 | 0.004–0.004 | n/a |
| GPU canvasClear | 0.143 | 0.143–0.143 | n/a |
| GPU computeLightVolume | 0.286 | 0.286–0.286 | n/a |
| GPU computeSunShadow | 0.012 | 0.012–0.012 | n/a |
| GPU computeVoxelAO | 0.015 | 0.015–0.015 | n/a |
| GPU computeVoxelAoPerAxis | 0.035 | 0.035–0.035 | n/a |
| GPU fbToScreen | 0.034 | 0.034–0.034 | n/a |
| GPU fogToTrixel | 0.012 | 0.012–0.012 | n/a |
| GPU guiToScreen | 0.110 | 0.110–0.110 | n/a |
| GPU lightingOverflow | 0.025 | 0.025–0.025 | n/a |
| GPU lightingToTrixel | 0.015 | 0.015–0.015 | n/a |
| GPU perAxisCellCompact | 0.080 | 0.080–0.080 | n/a |
| GPU perAxisSurfaceFb | 0.270 | 0.270–0.270 | n/a |
| GPU textToTrixel | 0.110 | 0.110–0.110 | n/a |
| GPU trixelToFb | 0.153 | 0.153–0.153 | n/a |
| GPU voxelCompact | 0.240 | 0.240–0.240 | n/a |
| GPU voxelPerAxisFinalize | 0.213 | 0.213–0.213 | n/a |
| GPU voxelPerAxisOverflow | 0.680 | 0.680–0.680 | n/a |
| GPU voxelPerAxisStore | 0.296 | 0.296–0.296 | n/a |
| GPU voxelSunFaces | 3.713 | 3.713–3.713 | n/a |
| input_to_present mean | 15.834 | 15.834–15.834 | n/a |
| input_to_present p99 | 24.872 | 24.872–24.872 | n/a |
| cursor_to_present mean | 10.414 | 10.414–10.414 | n/a |
| cursor_to_present p99 | 11.759 | 11.759–11.759 | n/a |
| frame_start_to_submit mean | 7.498 | 7.498–7.498 | n/a |
| frame_start_to_submit p99 | 8.941 | 8.941–8.941 | n/a |
| submit_to_present mean | 6.156 | 6.156–6.156 | n/a |
| submit_to_present p99 | 7.470 | 7.470–7.470 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 15 of each run excluded | 45 | 13.765 | 15.262 | 15.801 | 15.801 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.00 | 1.00–1.00 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 60 / 60 | 0 | 60 | 45.000 (0.000) | 11889 / 0 (59) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 45 / 45 | 0 | 0.00% (0-3) | 9=11 10=7 11=9 12=11 13=7 | 0.0004 |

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
