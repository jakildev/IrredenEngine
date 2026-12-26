| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 23.960 | 23.960–23.960 | n/a |
| frame p95 | 25.050 | 25.050–25.050 | n/a |
| frame p99 | 346.710 | 346.710–346.710 | n/a |
| steady frame avg | 18.020 | 18.020–18.020 | n/a |
| steady frame p95 | 23.120 | 23.120–23.120 | n/a |
| steady frame p99 | 23.620 | 23.620–23.620 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 5.895 | 5.895–5.895 | n/a |
| frame split RENDER | 5.482 | 5.482–5.482 | n/a |
| frame split GPU | 8.113 | 8.113–8.113 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 4.469 | 4.469–4.469 | n/a |
| GPU frame commandBufferSpans | 8.113 | 8.113–8.113 | n/a |
| GPU frame envelope | 8.113 | 8.113–8.113 | n/a |
| GPU exclusive stage sum | 8.424 | 8.424–8.424 | n/a |
| GPU bakeSunShadowMap | 0.098 | 0.098–0.098 | n/a |
| GPU canvasClear | 0.202 | 0.202–0.202 | n/a |
| GPU computeLightVolume | 0.401 | 0.401–0.401 | n/a |
| GPU computeSunShadow | 0.048 | 0.048–0.048 | n/a |
| GPU computeVoxelAO | 0.017 | 0.017–0.017 | n/a |
| GPU computeVoxelAoPerAxis | 0.046 | 0.046–0.046 | n/a |
| GPU fbToScreen | 0.058 | 0.058–0.058 | n/a |
| GPU fogToTrixel | 0.015 | 0.015–0.015 | n/a |
| GPU guiToScreen | 0.180 | 0.180–0.180 | n/a |
| GPU lightingOverflow | 0.045 | 0.045–0.045 | n/a |
| GPU lightingToTrixel | 0.018 | 0.018–0.018 | n/a |
| GPU perAxisCellCompact | 0.146 | 0.146–0.146 | n/a |
| GPU perAxisSurfaceFb | 0.391 | 0.391–0.391 | n/a |
| GPU textToTrixel | 0.119 | 0.119–0.119 | n/a |
| GPU trixelToFb | 0.348 | 0.348–0.348 | n/a |
| GPU voxelCompact | 0.452 | 0.452–0.452 | n/a |
| GPU voxelPerAxisFinalize | 0.199 | 0.199–0.199 | n/a |
| GPU voxelPerAxisOverflow | 0.961 | 0.961–0.961 | n/a |
| GPU voxelPerAxisStore | 0.170 | 0.170–0.170 | n/a |
| GPU voxelSunFaces | 4.509 | 4.509–4.509 | n/a |
| input_to_present mean | 17.443 | 17.443–17.443 | n/a |
| input_to_present p99 | 20.155 | 20.155–20.155 | n/a |
| cursor_to_present mean | 12.732 | 12.732–12.732 | n/a |
| cursor_to_present p99 | 15.415 | 15.415–15.415 | n/a |
| frame_start_to_submit mean | 9.427 | 9.427–9.427 | n/a |
| frame_start_to_submit p99 | 14.428 | 14.428–14.428 | n/a |
| submit_to_present mean | 8.483 | 8.483–8.483 | n/a |
| submit_to_present p99 | 11.213 | 11.213–11.213 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 15 of each run excluded | 45 | 18.021 | 23.118 | 23.620 | 23.620 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.20 | 1.20–1.20 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 60 / 60 | 0 | 60 | 45.000 (0.000) | 13168 / 0 (59) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 45 / 45 | 0 | 0.00% (0-3) | 9=11 10=16 11=3 12=9 13=6 | 0.0004 |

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
| sampled at each frame end | 760.4 | 760.4–760.4 |
