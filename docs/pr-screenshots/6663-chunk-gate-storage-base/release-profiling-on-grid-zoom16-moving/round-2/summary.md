| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 19.580 | 19.580–19.580 | n/a |
| frame p95 | 22.240 | 22.240–22.240 | n/a |
| frame p99 | 311.080 | 311.080–311.080 | n/a |
| steady frame avg | 13.620 | 13.620–13.620 | n/a |
| steady frame p95 | 19.070 | 19.070–19.070 | n/a |
| steady frame p99 | 22.240 | 22.240–22.240 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 3.997 | 3.997–3.997 | n/a |
| frame split RENDER | 5.158 | 5.158–5.158 | n/a |
| frame split GPU | 6.262 | 6.262–6.262 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 4.164 | 4.164–4.164 | n/a |
| GPU frame commandBufferSpans | 6.262 | 6.262–6.262 | n/a |
| GPU frame envelope | 6.262 | 6.262–6.262 | n/a |
| GPU exclusive stage sum | 6.142 | 6.142–6.142 | n/a |
| GPU bakeSunShadowMap | 0.005 | 0.005–0.005 | n/a |
| GPU canvasClear | 0.129 | 0.129–0.129 | n/a |
| GPU computeLightVolume | 0.321 | 0.321–0.321 | n/a |
| GPU computeSunShadow | 0.018 | 0.018–0.018 | n/a |
| GPU computeVoxelAO | 0.016 | 0.016–0.016 | n/a |
| GPU computeVoxelAoPerAxis | 0.042 | 0.042–0.042 | n/a |
| GPU fbToScreen | 0.038 | 0.038–0.038 | n/a |
| GPU fogToTrixel | 0.013 | 0.013–0.013 | n/a |
| GPU guiToScreen | 0.126 | 0.126–0.126 | n/a |
| GPU lightingOverflow | 0.027 | 0.027–0.027 | n/a |
| GPU lightingToTrixel | 0.016 | 0.016–0.016 | n/a |
| GPU perAxisCellCompact | 0.128 | 0.128–0.128 | n/a |
| GPU perAxisSurfaceFb | 0.301 | 0.301–0.301 | n/a |
| GPU textToTrixel | 0.115 | 0.115–0.115 | n/a |
| GPU trixelToFb | 0.196 | 0.196–0.196 | n/a |
| GPU voxelCompact | 0.294 | 0.294–0.294 | n/a |
| GPU voxelPerAxisFinalize | 0.167 | 0.167–0.167 | n/a |
| GPU voxelPerAxisOverflow | 0.734 | 0.734–0.734 | n/a |
| GPU voxelPerAxisStore | 0.146 | 0.146–0.146 | n/a |
| GPU voxelSunFaces | 3.311 | 3.311–3.311 | n/a |
| input_to_present mean | 16.033 | 16.033–16.033 | n/a |
| input_to_present p99 | 26.036 | 26.036–26.036 | n/a |
| cursor_to_present mean | 10.327 | 10.327–10.327 | n/a |
| cursor_to_present p99 | 15.241 | 15.241–15.241 | n/a |
| frame_start_to_submit mean | 7.336 | 7.336–7.336 | n/a |
| frame_start_to_submit p99 | 11.590 | 11.590–11.590 | n/a |
| submit_to_present mean | 6.170 | 6.170–6.170 | n/a |
| submit_to_present p99 | 11.242 | 11.242–11.242 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 15 of each run excluded | 45 | 13.621 | 19.071 | 22.235 | 22.235 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.00 | 1.00–1.00 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 60 / 60 | 0 | 60 | 45.000 (0.000) | 11889 / 0 (59) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 45 / 45 | 0 | 0.00% (0-3) | 4=2 5=2 7=1 8=1 9=8 10=5 11=8 12=10 13=8 | 0.0004 |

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
