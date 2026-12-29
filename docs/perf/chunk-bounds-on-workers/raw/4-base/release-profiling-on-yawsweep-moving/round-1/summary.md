| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 20.410 | 20.410–20.410 | n/a |
| frame p95 | 25.090 | 25.090–25.090 | n/a |
| frame p99 | 34.770 | 34.770–34.770 | n/a |
| steady frame avg | 18.660 | 18.660–18.660 | n/a |
| steady frame p95 | 25.090 | 25.090–25.090 | n/a |
| steady frame p99 | 26.070 | 26.070–26.070 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 4.607 | 4.607–4.607 | n/a |
| frame split RENDER | 6.478 | 6.478–6.478 | n/a |
| frame split GPU | 10.214 | 10.214–10.214 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -0.889 | -0.889–-0.889 | n/a |
| GPU frame commandBufferSpans | 10.214 | 10.214–10.214 | n/a |
| GPU frame envelope | 10.214 | 10.214–10.214 | n/a |
| GPU exclusive stage sum | 28.746 | 28.746–28.746 | n/a |
| GPU bakeSunShadowMap | 0.107 | 0.107–0.107 | n/a |
| GPU buildLightOcclusionGrid | 0.014 | 0.014–0.014 | n/a |
| GPU canvasClear | 0.141 | 0.141–0.141 | n/a |
| GPU cardinalSurfaceFb | 10.706 | 10.706–10.706 | n/a |
| GPU computeLightVolume | 0.280 | 0.280–0.280 | n/a |
| GPU computeSunShadow | 0.034 | 0.034–0.034 | n/a |
| GPU computeVoxelAO | 0.018 | 0.018–0.018 | n/a |
| GPU computeVoxelAoPerAxis | 0.042 | 0.042–0.042 | n/a |
| GPU fbToScreen | 0.030 | 0.030–0.030 | n/a |
| GPU fogToTrixel | 0.013 | 0.013–0.013 | n/a |
| GPU guiToScreen | 0.093 | 0.093–0.093 | n/a |
| GPU lightingOverflow | 0.037 | 0.037–0.037 | n/a |
| GPU lightingToTrixel | 0.016 | 0.016–0.016 | n/a |
| GPU perAxisCellCompact | 0.104 | 0.104–0.104 | n/a |
| GPU perAxisSurfaceFb | 1.791 | 1.791–1.791 | n/a |
| GPU textToTrixel | 0.125 | 0.125–0.125 | n/a |
| GPU trixelToFb | 0.334 | 0.334–0.334 | n/a |
| GPU voxelCardinalElect | 0.617 | 0.617–0.617 | n/a |
| GPU voxelCardinalOcclusion | 1.215 | 1.215–1.215 | n/a |
| GPU voxelCompact | 0.256 | 0.256–0.256 | n/a |
| GPU voxelPerAxisFinalize | 0.606 | 0.606–0.606 | n/a |
| GPU voxelPerAxisOverflow | 2.386 | 2.386–2.386 | n/a |
| GPU voxelPerAxisStore | 0.272 | 0.272–0.272 | n/a |
| GPU voxelStage1 | 5.382 | 5.382–5.382 | n/a |
| GPU voxelStage2 | 0.592 | 0.592–0.592 | n/a |
| GPU voxelSunFaces | 3.536 | 3.536–3.536 | n/a |
| input_to_present mean | 21.271 | 21.271–21.271 | n/a |
| input_to_present p99 | 32.264 | 32.264–32.264 | n/a |
| cursor_to_present mean | 17.160 | 17.160–17.160 | n/a |
| cursor_to_present p99 | 19.212 | 19.212–19.212 | n/a |
| frame_start_to_submit mean | 10.715 | 10.715–10.715 | n/a |
| frame_start_to_submit p99 | 13.692 | 13.692–13.692 | n/a |
| submit_to_present mean | 10.872 | 10.872–10.872 | n/a |
| submit_to_present p99 | 12.982 | 12.982–12.982 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 18.657 | 25.093 | 26.067 | 26.797 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.20 | 1.20–1.20 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (358.800) | 97526 / 0 (295) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 4=9 5=18 6=30 7=33 8=27 9=18 10=22 11=21 12=26 13=21 | 0.0005 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 3 | 6.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 41943040 | 67108864.0 |
| bufferStagedPatches | 43.502 | 43.502–43.502 | 44 | 13053.0 |
| bufferStagedBytes | 15932745.316 | 15932745.316–15932745.316 | 36140776 | 4784052696.0 |
| bufferStagedGpuCopies | 44.684 | 44.684–44.684 | 59 | 13586.0 |
| bufferStagedIndexBytes | 444352.284 | 444352.284–444352.284 | 3916032 | 211469568.0 |
| bufferFullReplacements | 27.796 | 27.796–27.796 | 28 | 8338.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 5.973 | 5.973–5.973 | 6 | 1792.0 |
| draws | 10.907 | 10.907–10.907 | 11 | 3272.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 766.9 | 766.9–766.9 |
