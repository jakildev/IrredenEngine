| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 23.510 | 23.510–23.510 | n/a |
| frame p95 | 26.440 | 26.440–26.440 | n/a |
| frame p99 | 36.560 | 36.560–36.560 | n/a |
| steady frame avg | 22.630 | 22.630–22.630 | n/a |
| steady frame p95 | 26.320 | 26.320–26.320 | n/a |
| steady frame p99 | 27.270 | 27.270–27.270 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 5.326 | 5.326–5.326 | n/a |
| frame split RENDER | 6.612 | 6.612–6.612 | n/a |
| frame split GPU | 10.112 | 10.112–10.112 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 1.457 | 1.457–1.457 | n/a |
| GPU frame commandBufferSpans | 10.112 | 10.112–10.112 | n/a |
| GPU frame envelope | 10.112 | 10.112–10.112 | n/a |
| GPU exclusive stage sum | 27.977 | 27.977–27.977 | n/a |
| GPU bakeSunShadowMap | 0.103 | 0.103–0.103 | n/a |
| GPU canvasClear | 0.131 | 0.131–0.131 | n/a |
| GPU cardinalSurfaceFb | 10.255 | 10.255–10.255 | n/a |
| GPU computeLightVolume | 0.268 | 0.268–0.268 | n/a |
| GPU computeSunShadow | 0.030 | 0.030–0.030 | n/a |
| GPU computeVoxelAO | 0.015 | 0.015–0.015 | n/a |
| GPU computeVoxelAoPerAxis | 0.042 | 0.042–0.042 | n/a |
| GPU fbToScreen | 0.031 | 0.031–0.031 | n/a |
| GPU fogToTrixel | 0.013 | 0.013–0.013 | n/a |
| GPU guiToScreen | 0.094 | 0.094–0.094 | n/a |
| GPU lightingOverflow | 0.035 | 0.035–0.035 | n/a |
| GPU lightingToTrixel | 0.014 | 0.014–0.014 | n/a |
| GPU perAxisCellCompact | 0.095 | 0.095–0.095 | n/a |
| GPU perAxisSurfaceFb | 1.794 | 1.794–1.794 | n/a |
| GPU textToTrixel | 0.123 | 0.123–0.123 | n/a |
| GPU trixelToFb | 0.348 | 0.348–0.348 | n/a |
| GPU voxelCardinalElect | 0.610 | 0.610–0.610 | n/a |
| GPU voxelCardinalOcclusion | 1.194 | 1.194–1.194 | n/a |
| GPU voxelCompact | 0.253 | 0.253–0.253 | n/a |
| GPU voxelPerAxisFinalize | 0.557 | 0.557–0.557 | n/a |
| GPU voxelPerAxisOverflow | 2.367 | 2.367–2.367 | n/a |
| GPU voxelPerAxisStore | 0.273 | 0.273–0.273 | n/a |
| GPU voxelStage1 | 5.250 | 5.250–5.250 | n/a |
| GPU voxelStage2 | 0.588 | 0.588–0.588 | n/a |
| GPU voxelSunFaces | 3.494 | 3.494–3.494 | n/a |
| input_to_present mean | 21.048 | 21.048–21.048 | n/a |
| input_to_present p99 | 23.240 | 23.240–23.240 | n/a |
| cursor_to_present mean | 17.209 | 17.209–17.209 | n/a |
| cursor_to_present p99 | 19.400 | 19.400–19.400 | n/a |
| frame_start_to_submit mean | 11.715 | 11.715–11.715 | n/a |
| frame_start_to_submit p99 | 14.788 | 14.788–14.788 | n/a |
| submit_to_present mean | 10.754 | 10.754–10.754 | n/a |
| submit_to_present p99 | 12.566 | 12.566–12.566 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 22.629 | 26.319 | 27.271 | 27.687 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.40 | 1.40–1.40 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (358.800) | 94789 / 0 (295) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | 0.00% (0-3) | 4=22 5=3 6=26 7=4 8=45 9=5 10=31 11=43 12=29 13=17 | 0.0003 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 3 | 6.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 41943040 | 67108864.0 |
| bufferStagedPatches | 43.493 | 43.493–43.493 | 44 | 13051.0 |
| bufferStagedBytes | 15923424.569 | 15923424.569–15923424.569 | 36140776 | 4781955544.0 |
| bufferStagedGpuCopies | 44.676 | 44.676–44.676 | 59 | 13584.0 |
| bufferStagedIndexBytes | 444352.284 | 444352.284–444352.284 | 3916032 | 211468548.0 |
| bufferFullReplacements | 27.787 | 27.787–27.787 | 28 | 8336.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 5.973 | 5.973–5.973 | 6 | 1792.0 |
| draws | 10.907 | 10.907–10.907 | 11 | 3272.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 766.9 | 766.9–766.9 |
