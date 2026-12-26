| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 9.620 | 9.620–9.620 | n/a |
| frame p95 | 11.250 | 11.250–11.250 | n/a |
| frame p99 | 11.360 | 11.360–11.360 | n/a |
| steady frame avg | 9.170 | 9.170–9.170 | n/a |
| steady frame p95 | 11.250 | 11.250–11.250 | n/a |
| steady frame p99 | 11.360 | 11.360–11.360 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.021 | 0.021–0.021 | n/a |
| frame split RENDER | 2.294 | 2.294–2.294 | n/a |
| frame split GPU | 7.808 | 7.808–7.808 | n/a |
| frame split Pacing | 2.703 | 2.703–2.703 | n/a |
| frame split Remainder | -3.203 | -3.203–-3.203 | n/a |
| GPU frame commandBufferSpans | 7.808 | 7.808–7.808 | n/a |
| GPU frame envelope | 7.808 | 7.808–7.808 | n/a |
| GPU exclusive stage sum | 8.432 | 8.432–8.432 | n/a |
| GPU bakeSunShadowMap | 0.104 | 0.104–0.104 | n/a |
| GPU buildLightOcclusionGrid | 0.017 | 0.017–0.017 | n/a |
| GPU canvasClear | 0.142 | 0.142–0.142 | n/a |
| GPU computeLightVolume | 0.262 | 0.262–0.262 | n/a |
| GPU computeSunShadow | 0.029 | 0.029–0.029 | n/a |
| GPU computeVoxelAO | 0.014 | 0.014–0.014 | n/a |
| GPU computeVoxelAoPerAxis | 0.035 | 0.035–0.035 | n/a |
| GPU fbToScreen | 0.028 | 0.028–0.028 | n/a |
| GPU fogToTrixel | 0.016 | 0.016–0.016 | n/a |
| GPU guiToScreen | 0.094 | 0.094–0.094 | n/a |
| GPU lightingOverflow | 0.034 | 0.034–0.034 | n/a |
| GPU lightingToTrixel | 0.014 | 0.014–0.014 | n/a |
| GPU perAxisCellCompact | 0.078 | 0.078–0.078 | n/a |
| GPU perAxisSurfaceFb | 0.586 | 0.586–0.586 | n/a |
| GPU textToTrixel | 0.120 | 0.120–0.120 | n/a |
| GPU trixelToFb | 0.469 | 0.469–0.469 | n/a |
| GPU voxelCompact | 0.248 | 0.248–0.248 | n/a |
| GPU voxelPerAxisFinalize | 0.719 | 0.719–0.719 | n/a |
| GPU voxelPerAxisOverflow | 2.356 | 2.356–2.356 | n/a |
| GPU voxelPerAxisStore | 0.389 | 0.389–0.389 | n/a |
| GPU voxelSunFaces | 2.676 | 2.676–2.676 | n/a |
| input_to_present mean | 14.407 | 14.407–14.407 | n/a |
| input_to_present p99 | 22.034 | 22.034–22.034 | n/a |
| cursor_to_present mean | 10.301 | 10.301–10.301 | n/a |
| cursor_to_present p99 | 11.164 | 11.164–11.164 | n/a |
| frame_start_to_submit mean | 2.410 | 2.410–2.410 | n/a |
| frame_start_to_submit p99 | 2.689 | 2.689–2.689 | n/a |
| submit_to_present mean | 7.957 | 7.957–7.957 | n/a |
| submit_to_present p99 | 8.820 | 8.820–8.820 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 15 of each run excluded | 45 | 9.173 | 11.246 | 11.359 | 11.359 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.60 | 0.60–0.60 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 60 / 60 | 0 | 60 | 45.000 (0.000) | 51719 / 0 (59) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 45 / 45 | 1 | 0.00% (0-3) | 7=1 9=7 10=13 11=6 12=10 13=8 | 0.0003 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 44.089 | 44.089–44.089 | 46 | 2629.0 |
| bufferStagedBytes | 813792.800 | 813792.800–813792.800 | 2129116 | 36865476.0 |
| bufferStagedGpuCopies | 44.089 | 44.089–44.089 | 46 | 2629.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 30.044 | 30.044–30.044 | 35 | 1772.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 5.911 | 5.911–5.911 | 6 | 356.0 |
| draws | 11.000 | 11.000–11.000 | 11 | 660.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 741.4 | 741.4–741.4 |
