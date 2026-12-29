| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 22.510 | 22.510–22.510 | n/a |
| frame p95 | 23.820 | 23.820–23.820 | n/a |
| frame p99 | 327.250 | 327.250–327.250 | n/a |
| steady frame avg | 16.170 | 16.170–16.170 | n/a |
| steady frame p95 | 18.250 | 18.250–18.250 | n/a |
| steady frame p99 | 18.450 | 18.450–18.450 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 4.928 | 4.928–4.928 | n/a |
| frame split RENDER | 5.308 | 5.308–5.308 | n/a |
| frame split GPU | 7.916 | 7.916–7.916 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 4.359 | 4.359–4.359 | n/a |
| GPU frame commandBufferSpans | 7.916 | 7.916–7.916 | n/a |
| GPU frame envelope | 7.916 | 7.916–7.916 | n/a |
| GPU exclusive stage sum | 8.210 | 8.210–8.210 | n/a |
| GPU bakeSunShadowMap | 0.009 | 0.009–0.009 | n/a |
| GPU canvasClear | 0.150 | 0.150–0.150 | n/a |
| GPU computeLightVolume | 0.405 | 0.405–0.405 | n/a |
| GPU computeSunShadow | 0.025 | 0.025–0.025 | n/a |
| GPU computeVoxelAO | 0.017 | 0.017–0.017 | n/a |
| GPU computeVoxelAoPerAxis | 0.056 | 0.056–0.056 | n/a |
| GPU fbToScreen | 0.050 | 0.050–0.050 | n/a |
| GPU fogToTrixel | 0.015 | 0.015–0.015 | n/a |
| GPU guiToScreen | 0.168 | 0.168–0.168 | n/a |
| GPU lightingOverflow | 0.032 | 0.032–0.032 | n/a |
| GPU lightingToTrixel | 0.019 | 0.019–0.019 | n/a |
| GPU perAxisCellCompact | 0.149 | 0.149–0.149 | n/a |
| GPU perAxisSurfaceFb | 0.379 | 0.379–0.379 | n/a |
| GPU textToTrixel | 0.125 | 0.125–0.125 | n/a |
| GPU trixelToFb | 0.286 | 0.286–0.286 | n/a |
| GPU voxelCompact | 0.457 | 0.457–0.457 | n/a |
| GPU voxelPerAxisFinalize | 0.208 | 0.208–0.208 | n/a |
| GPU voxelPerAxisOverflow | 0.989 | 0.989–0.989 | n/a |
| GPU voxelPerAxisStore | 0.178 | 0.178–0.178 | n/a |
| GPU voxelSunFaces | 4.493 | 4.493–4.493 | n/a |
| input_to_present mean | 16.320 | 16.320–16.320 | n/a |
| input_to_present p99 | 22.898 | 22.898–22.898 | n/a |
| cursor_to_present mean | 12.118 | 12.118–12.118 | n/a |
| cursor_to_present p99 | 14.259 | 14.259–14.259 | n/a |
| frame_start_to_submit mean | 8.157 | 8.157–8.157 | n/a |
| frame_start_to_submit p99 | 8.699 | 8.699–8.699 | n/a |
| submit_to_present mean | 7.902 | 7.902–7.902 | n/a |
| submit_to_present p99 | 10.018 | 10.018–10.018 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 15 of each run excluded | 45 | 16.171 | 18.248 | 18.448 | 18.448 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.10 | 1.10–1.10 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 60 / 60 | 0 | 60 | 45.000 (0.000) | 11889 / 0 (59) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 45 / 45 | 0 | 0.00% (0-3) | 4=5 5=7 6=2 7=8 8=6 9=6 10=2 11=2 12=1 13=6 | 0.0004 |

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
