| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 34.200 | 34.200–34.200 | n/a |
| frame p95 | 44.030 | 44.030–44.030 | n/a |
| frame p99 | 368.460 | 368.460–368.460 | n/a |
| steady frame avg | 26.930 | 26.930–26.930 | n/a |
| steady frame p95 | 31.680 | 31.680–31.680 | n/a |
| steady frame p99 | 39.000 | 39.000–39.000 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 10.581 | 10.581–10.581 | n/a |
| frame split RENDER | 5.803 | 5.803–5.803 | n/a |
| frame split GPU | 13.086 | 13.086–13.086 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 4.725 | 4.725–4.725 | n/a |
| GPU frame commandBufferSpans | 13.086 | 13.086–13.086 | n/a |
| GPU frame envelope | 13.086 | 13.086–13.086 | n/a |
| GPU exclusive stage sum | 15.027 | 15.027–15.027 | n/a |
| GPU bakeSunShadowMap | 1.538 | 1.538–1.538 | n/a |
| GPU canvasClear | 0.111 | 0.111–0.111 | n/a |
| GPU computeLightVolume | 0.430 | 0.430–0.430 | n/a |
| GPU computeSunShadow | 0.033 | 0.033–0.033 | n/a |
| GPU computeVoxelAO | 0.014 | 0.014–0.014 | n/a |
| GPU computeVoxelAoPerAxis | 0.242 | 0.242–0.242 | n/a |
| GPU fbToScreen | 0.031 | 0.031–0.031 | n/a |
| GPU fogToTrixel | 0.013 | 0.013–0.013 | n/a |
| GPU guiToScreen | 0.099 | 0.099–0.099 | n/a |
| GPU lightingOverflow | 0.041 | 0.041–0.041 | n/a |
| GPU lightingToTrixel | 0.013 | 0.013–0.013 | n/a |
| GPU perAxisCellCompact | 0.131 | 0.131–0.131 | n/a |
| GPU perAxisSurfaceFb | 6.107 | 6.107–6.107 | n/a |
| GPU textToTrixel | 0.126 | 0.126–0.126 | n/a |
| GPU trixelToFb | 1.572 | 1.572–1.572 | n/a |
| GPU voxelCompact | 0.212 | 0.212–0.212 | n/a |
| GPU voxelPerAxisFinalize | 0.157 | 0.157–0.157 | n/a |
| GPU voxelPerAxisOverflow | 0.572 | 0.572–0.572 | n/a |
| GPU voxelPerAxisStore | 0.235 | 0.235–0.235 | n/a |
| GPU voxelSunFaces | 3.349 | 3.349–3.349 | n/a |
| input_to_present mean | 23.199 | 23.199–23.199 | n/a |
| input_to_present p99 | 27.434 | 27.434–27.434 | n/a |
| cursor_to_present mean | 17.710 | 17.710–17.710 | n/a |
| cursor_to_present p99 | 21.385 | 21.385–21.385 | n/a |
| frame_start_to_submit mean | 13.608 | 13.608–13.608 | n/a |
| frame_start_to_submit p99 | 25.430 | 25.430–25.430 | n/a |
| submit_to_present mean | 13.204 | 13.204–13.204 | n/a |
| submit_to_present p99 | 16.744 | 16.744–16.744 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 15 of each run excluded | 45 | 26.932 | 31.680 | 38.999 | 38.999 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.80 | 1.80–1.80 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 60 / 60 | 0 | 60 | 45.000 (0.000) | 13168 / 0 (59) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 45 / 45 | 0 | 0.00% (0-3) | 4=11 5=4 6=7 7=8 8=9 9=1 11=2 13=3 | 0.0004 |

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
| sampled at each frame end | 968.4 | 968.4–968.4 |
