| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 20.090 | 20.090–20.090 | n/a |
| frame p95 | 23.190 | 23.190–23.190 | n/a |
| frame p99 | 321.160 | 321.160–321.160 | n/a |
| steady frame avg | 13.470 | 13.470–13.470 | n/a |
| steady frame p95 | 14.520 | 14.520–14.520 | n/a |
| steady frame p99 | 14.680 | 14.680–14.680 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 3.871 | 3.871–3.871 | n/a |
| frame split RENDER | 5.377 | 5.377–5.377 | n/a |
| frame split GPU | 6.719 | 6.719–6.719 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 4.119 | 4.119–4.119 | n/a |
| GPU frame commandBufferSpans | 6.719 | 6.719–6.719 | n/a |
| GPU frame envelope | 6.719 | 6.719–6.719 | n/a |
| GPU exclusive stage sum | 6.374 | 6.374–6.374 | n/a |
| GPU bakeSunShadowMap | 0.004 | 0.004–0.004 | n/a |
| GPU canvasClear | 0.147 | 0.147–0.147 | n/a |
| GPU computeLightVolume | 0.285 | 0.285–0.285 | n/a |
| GPU computeSunShadow | 0.014 | 0.014–0.014 | n/a |
| GPU computeVoxelAO | 0.016 | 0.016–0.016 | n/a |
| GPU computeVoxelAoPerAxis | 0.037 | 0.037–0.037 | n/a |
| GPU fbToScreen | 0.038 | 0.038–0.038 | n/a |
| GPU fogToTrixel | 0.012 | 0.012–0.012 | n/a |
| GPU guiToScreen | 0.109 | 0.109–0.109 | n/a |
| GPU lightingOverflow | 0.025 | 0.025–0.025 | n/a |
| GPU lightingToTrixel | 0.015 | 0.015–0.015 | n/a |
| GPU perAxisCellCompact | 0.092 | 0.092–0.092 | n/a |
| GPU perAxisSurfaceFb | 0.273 | 0.273–0.273 | n/a |
| GPU textToTrixel | 0.110 | 0.110–0.110 | n/a |
| GPU trixelToFb | 0.173 | 0.173–0.173 | n/a |
| GPU voxelCompact | 0.255 | 0.255–0.255 | n/a |
| GPU voxelPerAxisFinalize | 0.222 | 0.222–0.222 | n/a |
| GPU voxelPerAxisOverflow | 0.675 | 0.675–0.675 | n/a |
| GPU voxelPerAxisStore | 0.246 | 0.246–0.246 | n/a |
| GPU voxelSunFaces | 3.626 | 3.626–3.626 | n/a |
| input_to_present mean | 15.852 | 15.852–15.852 | n/a |
| input_to_present p99 | 24.767 | 24.767–24.767 | n/a |
| cursor_to_present mean | 10.408 | 10.408–10.408 | n/a |
| cursor_to_present p99 | 10.833 | 10.833–10.833 | n/a |
| frame_start_to_submit mean | 7.127 | 7.127–7.127 | n/a |
| frame_start_to_submit p99 | 8.272 | 8.272–8.272 | n/a |
| submit_to_present mean | 6.219 | 6.219–6.219 | n/a |
| submit_to_present p99 | 6.591 | 6.591–6.591 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 15 of each run excluded | 45 | 13.468 | 14.525 | 14.682 | 14.682 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.00 | 1.00–1.00 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 60 / 60 | 0 | 60 | 45.000 (0.000) | 11889 / 0 (59) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 45 / 45 | 0 | 0.00% (0-3) | 4=2 5=3 6=3 7=6 8=5 9=1 10=4 11=8 12=10 13=3 | 0.0012 |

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
