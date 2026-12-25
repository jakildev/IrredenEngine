| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 27.210 | 27.210–27.210 | n/a |
| frame p95 | 34.400 | 34.400–34.400 | n/a |
| frame p99 | 53.980 | 53.980–53.980 | n/a |
| steady frame avg | 26.020 | 26.020–26.020 | n/a |
| steady frame p95 | 33.170 | 33.170–33.170 | n/a |
| steady frame p99 | 37.830 | 37.830–37.830 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 9.938 | 9.938–9.938 | n/a |
| frame split RENDER | 5.681 | 5.681–5.681 | n/a |
| frame split GPU | 10.016 | 10.016–10.016 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 1.579 | 1.579–1.579 | n/a |
| GPU frame commandBufferSpans | 10.016 | 10.016–10.016 | n/a |
| GPU frame envelope | 10.016 | 10.016–10.016 | n/a |
| GPU exclusive stage sum | 29.507 | 29.507–29.507 | n/a |
| GPU bakeSunShadowMap | 0.107 | 0.107–0.107 | n/a |
| GPU canvasClear | 0.136 | 0.136–0.136 | n/a |
| GPU cardinalSurfaceFb | 11.514 | 11.514–11.514 | n/a |
| GPU computeLightVolume | 0.266 | 0.266–0.266 | n/a |
| GPU computeSunShadow | 0.027 | 0.027–0.027 | n/a |
| GPU computeVoxelAO | 0.016 | 0.016–0.016 | n/a |
| GPU computeVoxelAoPerAxis | 0.036 | 0.036–0.036 | n/a |
| GPU fbToScreen | 0.042 | 0.042–0.042 | n/a |
| GPU fogToTrixel | 0.013 | 0.013–0.013 | n/a |
| GPU guiToScreen | 0.109 | 0.109–0.109 | n/a |
| GPU lightingOverflow | 0.036 | 0.036–0.036 | n/a |
| GPU lightingToTrixel | 0.014 | 0.014–0.014 | n/a |
| GPU perAxisCellCompact | 0.097 | 0.097–0.097 | n/a |
| GPU perAxisSurfaceFb | 1.736 | 1.736–1.736 | n/a |
| GPU textToTrixel | 0.119 | 0.119–0.119 | n/a |
| GPU trixelToFb | 0.323 | 0.323–0.323 | n/a |
| GPU voxelCardinalElect | 0.585 | 0.585–0.585 | n/a |
| GPU voxelCardinalOcclusion | 1.247 | 1.247–1.247 | n/a |
| GPU voxelCompact | 0.252 | 0.252–0.252 | n/a |
| GPU voxelPerAxisFinalize | 0.582 | 0.582–0.582 | n/a |
| GPU voxelPerAxisOverflow | 2.350 | 2.350–2.350 | n/a |
| GPU voxelPerAxisStore | 0.318 | 0.318–0.318 | n/a |
| GPU voxelStage1 | 5.493 | 5.493–5.493 | n/a |
| GPU voxelStage2 | 0.531 | 0.531–0.531 | n/a |
| GPU voxelSunFaces | 3.556 | 3.556–3.556 | n/a |
| input_to_present mean | 22.233 | 22.233–22.233 | n/a |
| input_to_present p99 | 26.743 | 26.743–26.743 | n/a |
| cursor_to_present mean | 16.162 | 16.162–16.162 | n/a |
| cursor_to_present p99 | 19.099 | 19.099–19.099 | n/a |
| frame_start_to_submit mean | 15.229 | 15.229–15.229 | n/a |
| frame_start_to_submit p99 | 28.257 | 28.257–28.257 | n/a |
| submit_to_present mean | 10.673 | 10.673–10.673 | n/a |
| submit_to_present p99 | 13.022 | 13.022–13.022 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 26.022 | 33.173 | 37.826 | 53.977 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.60 | 1.60–1.60 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (358.800) | 87098 / 0 (295) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | 0.00% (0-3) | 4=48 5=38 6=52 7=49 8=37 12=1 | 0.0004 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 3 | 6.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 41943040 | 67108864.0 |
| bufferStagedPatches | 43.493 | 43.493–43.493 | 44 | 13051.0 |
| bufferStagedBytes | 15923328.996 | 15923328.996–15923328.996 | 36140776 | 4781929928.0 |
| bufferStagedGpuCopies | 44.680 | 44.680–44.680 | 59 | 13585.0 |
| bufferStagedIndexBytes | 444338.631 | 444338.631–444338.631 | 3916032 | 211465472.0 |
| bufferFullReplacements | 27.787 | 27.787–27.787 | 28 | 8336.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 5.973 | 5.973–5.973 | 6 | 1792.0 |
| draws | 10.907 | 10.907–10.907 | 11 | 3272.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 766.9 | 766.9–766.9 |
