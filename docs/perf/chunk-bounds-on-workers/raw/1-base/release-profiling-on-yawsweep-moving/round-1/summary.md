| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 20.660 | 20.660–20.660 | n/a |
| frame p95 | 25.290 | 25.290–25.290 | n/a |
| frame p99 | 35.580 | 35.580–35.580 | n/a |
| steady frame avg | 18.800 | 18.800–18.800 | n/a |
| steady frame p95 | 25.290 | 25.290–25.290 | n/a |
| steady frame p99 | 26.240 | 26.240–26.240 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 4.720 | 4.720–4.720 | n/a |
| frame split RENDER | 6.540 | 6.540–6.540 | n/a |
| frame split GPU | 10.177 | 10.177–10.177 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -0.775 | -0.775–-0.775 | n/a |
| GPU frame commandBufferSpans | 10.177 | 10.177–10.177 | n/a |
| GPU frame envelope | 10.177 | 10.177–10.177 | n/a |
| GPU exclusive stage sum | 28.656 | 28.656–28.656 | n/a |
| GPU bakeSunShadowMap | 0.108 | 0.108–0.108 | n/a |
| GPU buildLightOcclusionGrid | 0.021 | 0.021–0.021 | n/a |
| GPU canvasClear | 0.133 | 0.133–0.133 | n/a |
| GPU cardinalSurfaceFb | 10.477 | 10.477–10.477 | n/a |
| GPU computeLightVolume | 0.277 | 0.277–0.277 | n/a |
| GPU computeSunShadow | 0.033 | 0.033–0.033 | n/a |
| GPU computeVoxelAO | 0.017 | 0.017–0.017 | n/a |
| GPU computeVoxelAoPerAxis | 0.044 | 0.044–0.044 | n/a |
| GPU fbToScreen | 0.030 | 0.030–0.030 | n/a |
| GPU fogToTrixel | 0.013 | 0.013–0.013 | n/a |
| GPU guiToScreen | 0.093 | 0.093–0.093 | n/a |
| GPU lightingOverflow | 0.037 | 0.037–0.037 | n/a |
| GPU lightingToTrixel | 0.015 | 0.015–0.015 | n/a |
| GPU perAxisCellCompact | 0.101 | 0.101–0.101 | n/a |
| GPU perAxisSurfaceFb | 1.799 | 1.799–1.799 | n/a |
| GPU textToTrixel | 0.125 | 0.125–0.125 | n/a |
| GPU trixelToFb | 0.326 | 0.326–0.326 | n/a |
| GPU voxelCardinalElect | 0.615 | 0.615–0.615 | n/a |
| GPU voxelCardinalOcclusion | 1.183 | 1.183–1.183 | n/a |
| GPU voxelCompact | 0.260 | 0.260–0.260 | n/a |
| GPU voxelPerAxisFinalize | 0.599 | 0.599–0.599 | n/a |
| GPU voxelPerAxisOverflow | 2.364 | 2.364–2.364 | n/a |
| GPU voxelPerAxisStore | 0.276 | 0.276–0.276 | n/a |
| GPU voxelStage1 | 5.574 | 5.574–5.574 | n/a |
| GPU voxelStage2 | 0.590 | 0.590–0.590 | n/a |
| GPU voxelSunFaces | 3.545 | 3.545–3.545 | n/a |
| input_to_present mean | 21.327 | 21.327–21.327 | n/a |
| input_to_present p99 | 31.899 | 31.899–31.899 | n/a |
| cursor_to_present mean | 17.199 | 17.199–17.199 | n/a |
| cursor_to_present p99 | 19.113 | 19.113–19.113 | n/a |
| frame_start_to_submit mean | 10.816 | 10.816–10.816 | n/a |
| frame_start_to_submit p99 | 13.952 | 13.952–13.952 | n/a |
| submit_to_present mean | 10.872 | 10.872–10.872 | n/a |
| submit_to_present p99 | 12.863 | 12.863–12.863 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 18.798 | 25.290 | 26.243 | 26.717 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.20 | 1.20–1.20 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (358.800) | 91654 / 0 (295) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 4=30 5=24 6=19 7=17 8=17 9=25 10=23 11=19 12=30 13=21 | 0.0003 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 3 | 6.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 41943040 | 67108864.0 |
| bufferStagedPatches | 43.502 | 43.502–43.502 | 46 | 13053.0 |
| bufferStagedBytes | 15932727.111 | 15932727.111–15932727.111 | 36140776 | 4784048600.0 |
| bufferStagedGpuCopies | 44.680 | 44.680–44.680 | 59 | 13585.0 |
| bufferStagedIndexBytes | 444343.182 | 444343.182–444343.182 | 3916032 | 211467520.0 |
| bufferFullReplacements | 27.787 | 27.787–27.787 | 28 | 8336.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 5.973 | 5.973–5.973 | 6 | 1792.0 |
| draws | 10.907 | 10.907–10.907 | 11 | 3272.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 766.9 | 766.9–766.9 |
