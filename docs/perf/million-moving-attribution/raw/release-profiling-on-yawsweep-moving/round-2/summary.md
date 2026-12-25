| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 21.110 | 21.110–21.110 | n/a |
| frame p95 | 26.300 | 26.300–26.300 | n/a |
| frame p99 | 41.990 | 41.990–41.990 | n/a |
| steady frame avg | 19.510 | 19.510–19.510 | n/a |
| steady frame p95 | 26.270 | 26.270–26.270 | n/a |
| steady frame p99 | 28.220 | 28.220–28.220 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 6.186 | 6.186–6.186 | n/a |
| frame split RENDER | 5.156 | 5.156–5.156 | n/a |
| frame split GPU | 10.033 | 10.033–10.033 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -0.267 | -0.267–-0.267 | n/a |
| GPU frame commandBufferSpans | 10.033 | 10.033–10.033 | n/a |
| GPU frame envelope | 10.033 | 10.033–10.033 | n/a |
| GPU exclusive stage sum | 29.009 | 29.009–29.009 | n/a |
| GPU bakeSunShadowMap | 0.105 | 0.105–0.105 | n/a |
| GPU buildLightOcclusionGrid | 0.015 | 0.015–0.015 | n/a |
| GPU canvasClear | 0.134 | 0.134–0.134 | n/a |
| GPU cardinalSurfaceFb | 11.093 | 11.093–11.093 | n/a |
| GPU computeLightVolume | 0.269 | 0.269–0.269 | n/a |
| GPU computeSunShadow | 0.028 | 0.028–0.028 | n/a |
| GPU computeVoxelAO | 0.015 | 0.015–0.015 | n/a |
| GPU computeVoxelAoPerAxis | 0.034 | 0.034–0.034 | n/a |
| GPU fbToScreen | 0.032 | 0.032–0.032 | n/a |
| GPU fogToTrixel | 0.013 | 0.013–0.013 | n/a |
| GPU guiToScreen | 0.097 | 0.097–0.097 | n/a |
| GPU lightingOverflow | 0.037 | 0.037–0.037 | n/a |
| GPU lightingToTrixel | 0.015 | 0.015–0.015 | n/a |
| GPU perAxisCellCompact | 0.100 | 0.100–0.100 | n/a |
| GPU perAxisSurfaceFb | 1.797 | 1.797–1.797 | n/a |
| GPU textToTrixel | 0.119 | 0.119–0.119 | n/a |
| GPU trixelToFb | 0.324 | 0.324–0.324 | n/a |
| GPU voxelCardinalElect | 0.618 | 0.618–0.618 | n/a |
| GPU voxelCardinalOcclusion | 1.218 | 1.218–1.218 | n/a |
| GPU voxelCompact | 0.253 | 0.253–0.253 | n/a |
| GPU voxelPerAxisFinalize | 0.604 | 0.604–0.604 | n/a |
| GPU voxelPerAxisOverflow | 2.352 | 2.352–2.352 | n/a |
| GPU voxelPerAxisStore | 0.294 | 0.294–0.294 | n/a |
| GPU voxelStage1 | 5.382 | 5.382–5.382 | n/a |
| GPU voxelStage2 | 0.562 | 0.562–0.562 | n/a |
| GPU voxelSunFaces | 3.500 | 3.500–3.500 | n/a |
| input_to_present mean | 20.965 | 20.965–20.965 | n/a |
| input_to_present p99 | 23.779 | 23.779–23.779 | n/a |
| cursor_to_present mean | 15.718 | 15.718–15.718 | n/a |
| cursor_to_present p99 | 18.209 | 18.209–18.209 | n/a |
| frame_start_to_submit mean | 11.099 | 11.099–11.099 | n/a |
| frame_start_to_submit p99 | 16.697 | 16.697–16.697 | n/a |
| submit_to_present mean | 10.721 | 10.721–10.721 | n/a |
| submit_to_present p99 | 13.064 | 13.064–13.064 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 19.512 | 26.272 | 28.219 | 29.618 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.20 | 1.20–1.20 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (358.800) | 102574 / 0 (295) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 4=46 5=48 6=35 7=51 8=45 | 0.0005 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 3 | 6.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 41943040 | 67108864.0 |
| bufferStagedPatches | 43.507 | 43.507–43.507 | 47 | 13054.0 |
| bufferStagedBytes | 15932814.987 | 15932814.987–15932814.987 | 36140776 | 4784068372.0 |
| bufferStagedGpuCopies | 44.689 | 44.689–44.689 | 59 | 13587.0 |
| bufferStagedIndexBytes | 444352.284 | 444352.284–444352.284 | 3916032 | 211469568.0 |
| bufferFullReplacements | 27.796 | 27.796–27.796 | 30 | 8338.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 5.973 | 5.973–5.973 | 6 | 1792.0 |
| draws | 10.907 | 10.907–10.907 | 11 | 3272.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 766.9 | 766.9–766.9 |
