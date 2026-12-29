| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 8.420 | 8.420–8.420 | n/a |
| frame p95 | 9.040 | 9.040–9.040 | n/a |
| frame p99 | 9.550 | 9.550–9.550 | n/a |
| steady frame avg | 8.360 | 8.360–8.360 | n/a |
| steady frame p95 | 9.000 | 9.000–9.000 | n/a |
| steady frame p99 | 9.220 | 9.220–9.220 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.019 | 0.019–0.019 | n/a |
| frame split RENDER | 1.385 | 1.385–1.385 | n/a |
| frame split GPU | 6.390 | 6.390–6.390 | n/a |
| frame split Pacing | 3.425 | 3.425–3.425 | n/a |
| frame split Remainder | -2.801 | -2.801–-2.801 | n/a |
| GPU frame commandBufferSpans | 6.390 | 6.390–6.390 | n/a |
| GPU frame envelope | 6.390 | 6.390–6.390 | n/a |
| GPU exclusive stage sum | 6.412 | 6.412–6.412 | n/a |
| GPU bakeSunShadowMap | 0.003 | 0.003–0.003 | n/a |
| GPU buildLightOcclusionGrid | 0.019 | 0.019–0.019 | n/a |
| GPU canvasClear | 0.150 | 0.150–0.150 | n/a |
| GPU computeLightVolume | 0.340 | 0.340–0.340 | n/a |
| GPU computeSunShadow | 0.015 | 0.015–0.015 | n/a |
| GPU computeVoxelAO | 0.017 | 0.017–0.017 | n/a |
| GPU computeVoxelAoPerAxis | 0.043 | 0.043–0.043 | n/a |
| GPU fbToScreen | 0.044 | 0.044–0.044 | n/a |
| GPU fogToTrixel | 0.014 | 0.014–0.014 | n/a |
| GPU guiToScreen | 0.143 | 0.143–0.143 | n/a |
| GPU lightingOverflow | 0.031 | 0.031–0.031 | n/a |
| GPU lightingToTrixel | 0.019 | 0.019–0.019 | n/a |
| GPU perAxisCellCompact | 0.115 | 0.115–0.115 | n/a |
| GPU perAxisSurfaceFb | 0.336 | 0.336–0.336 | n/a |
| GPU textToTrixel | 0.118 | 0.118–0.118 | n/a |
| GPU trixelToFb | 0.246 | 0.246–0.246 | n/a |
| GPU voxelCompact | 0.139 | 0.139–0.139 | n/a |
| GPU voxelPerAxisFinalize | 0.161 | 0.161–0.161 | n/a |
| GPU voxelPerAxisOverflow | 0.913 | 0.913–0.913 | n/a |
| GPU voxelPerAxisStore | 0.126 | 0.126–0.126 | n/a |
| GPU voxelSunFaces | 3.418 | 3.418–3.418 | n/a |
| input_to_present mean | 12.751 | 12.751–12.751 | n/a |
| input_to_present p99 | 25.990 | 25.990–25.990 | n/a |
| cursor_to_present mean | 8.001 | 8.001–8.001 | n/a |
| cursor_to_present p99 | 11.270 | 11.270–11.270 | n/a |
| frame_start_to_submit mean | 1.561 | 1.561–1.561 | n/a |
| frame_start_to_submit p99 | 4.225 | 4.225–4.225 | n/a |
| submit_to_present mean | 6.495 | 6.495–6.495 | n/a |
| submit_to_present p99 | 7.579 | 7.579–7.579 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 15 of each run excluded | 45 | 8.364 | 9.000 | 9.221 | 9.221 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.50 | 0.50–0.50 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 60 / 60 | 0 | 60 | 45.000 (0.000) | 5135 / 0 (60) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 45 / 45 | 1 | 37.78% (0-3) | 0=7 1=3 2=6 3=1 9=18 10=3 11=4 12=2 13=1 | 0.0003 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 40.844 | 40.844–40.844 | 43 | 2438.0 |
| bufferStagedBytes | 718106.311 | 718106.311–718106.311 | 2129068 | 32558864.0 |
| bufferStagedGpuCopies | 40.844 | 40.844–40.844 | 43 | 2438.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 28.978 | 28.978–28.978 | 33 | 1724.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 6.000 | 6.000–6.000 | 6 | 360.0 |
| draws | 11.000 | 11.000–11.000 | 11 | 660.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 734.9 | 734.9–734.9 |
