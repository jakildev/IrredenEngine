| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 19.390 | 19.390–19.390 | n/a |
| frame p95 | 22.760 | 22.760–22.760 | n/a |
| frame p99 | 332.360 | 332.360–332.360 | n/a |
| steady frame avg | 12.510 | 12.510–12.510 | n/a |
| steady frame p95 | 13.890 | 13.890–13.890 | n/a |
| steady frame p99 | 15.030 | 15.030–15.030 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 4.104 | 4.104–4.104 | n/a |
| frame split RENDER | 5.272 | 5.272–5.272 | n/a |
| frame split GPU | 5.617 | 5.617–5.617 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 4.400 | 4.400–4.400 | n/a |
| GPU frame commandBufferSpans | 5.617 | 5.617–5.617 | n/a |
| GPU frame envelope | 5.617 | 5.617–5.617 | n/a |
| GPU exclusive stage sum | 5.553 | 5.553–5.553 | n/a |
| GPU bakeSunShadowMap | 0.008 | 0.008–0.008 | n/a |
| GPU canvasClear | 0.128 | 0.128–0.128 | n/a |
| GPU computeLightVolume | 0.293 | 0.293–0.293 | n/a |
| GPU computeSunShadow | 0.013 | 0.013–0.013 | n/a |
| GPU computeVoxelAO | 0.015 | 0.015–0.015 | n/a |
| GPU computeVoxelAoPerAxis | 0.039 | 0.039–0.039 | n/a |
| GPU fbToScreen | 0.034 | 0.034–0.034 | n/a |
| GPU fogToTrixel | 0.012 | 0.012–0.012 | n/a |
| GPU guiToScreen | 0.112 | 0.112–0.112 | n/a |
| GPU lightingOverflow | 0.025 | 0.025–0.025 | n/a |
| GPU lightingToTrixel | 0.015 | 0.015–0.015 | n/a |
| GPU perAxisCellCompact | 0.128 | 0.128–0.128 | n/a |
| GPU perAxisSurfaceFb | 0.275 | 0.275–0.275 | n/a |
| GPU textToTrixel | 0.112 | 0.112–0.112 | n/a |
| GPU trixelToFb | 0.155 | 0.155–0.155 | n/a |
| GPU voxelCompact | 0.259 | 0.259–0.259 | n/a |
| GPU voxelPerAxisFinalize | 0.163 | 0.163–0.163 | n/a |
| GPU voxelPerAxisOverflow | 0.659 | 0.659–0.659 | n/a |
| GPU voxelPerAxisStore | 0.168 | 0.168–0.168 | n/a |
| GPU voxelSunFaces | 2.940 | 2.940–2.940 | n/a |
| input_to_present mean | 15.641 | 15.641–15.641 | n/a |
| input_to_present p99 | 22.877 | 22.877–22.877 | n/a |
| cursor_to_present mean | 9.371 | 9.371–9.371 | n/a |
| cursor_to_present p99 | 10.571 | 10.571–10.571 | n/a |
| frame_start_to_submit mean | 7.233 | 7.233–7.233 | n/a |
| frame_start_to_submit p99 | 8.910 | 8.910–8.910 | n/a |
| submit_to_present mean | 5.170 | 5.170–5.170 | n/a |
| submit_to_present p99 | 6.325 | 6.325–6.325 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 15 of each run excluded | 45 | 12.507 | 13.890 | 15.030 | 15.030 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.00 | 1.00–1.00 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 60 / 60 | 0 | 60 | 45.000 (0.000) | 11889 / 0 (59) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 45 / 45 | 0 | 0.00% (0-3) | 9=8 10=10 11=10 12=5 13=12 | 0.0004 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 3 | 5.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 41943040 | 62914560.0 |
| bufferStagedPatches | 41.000 | 41.000–41.000 | 44 | 2463.0 |
| bufferStagedBytes | 11568016.000 | 11568016.000–11568016.000 | 36141272 | 718585512.0 |
| bufferStagedGpuCopies | 41.000 | 41.000–41.000 | 44 | 2463.0 |
| bufferStagedIndexBytes | 2887936.000 | 2887936.000–2887936.000 | 2887936 | 170371048.0 |
| bufferFullReplacements | 28.000 | 28.000–28.000 | 28 | 1679.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 6.000 | 6.000–6.000 | 6 | 360.0 |
| draws | 11.000 | 11.000–11.000 | 11 | 660.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 750.9 | 750.9–750.9 |
