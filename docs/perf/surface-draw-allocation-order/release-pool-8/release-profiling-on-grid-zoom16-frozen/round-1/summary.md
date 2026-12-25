| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 8.400 | 8.400–8.400 | n/a |
| frame p95 | 8.960 | 8.960–8.960 | n/a |
| frame p99 | 9.240 | 9.240–9.240 | n/a |
| steady frame avg | 8.390 | 8.390–8.390 | n/a |
| steady frame p95 | 8.960 | 8.960–8.960 | n/a |
| steady frame p99 | 9.240 | 9.240–9.240 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.016 | 0.016–0.016 | n/a |
| frame split RENDER | 1.070 | 1.070–1.070 | n/a |
| frame split GPU | 6.687 | 6.687–6.687 | n/a |
| frame split Pacing | 3.835 | 3.835–3.835 | n/a |
| frame split Remainder | -3.204 | -3.204–-3.204 | n/a |
| GPU frame commandBufferSpans | 6.687 | 6.687–6.687 | n/a |
| GPU frame envelope | 6.687 | 6.687–6.687 | n/a |
| GPU exclusive stage sum | 6.679 | 6.679–6.679 | n/a |
| GPU bakeSunShadowMap | 0.074 | 0.074–0.074 | n/a |
| GPU buildLightOcclusionGrid | 0.019 | 0.019–0.019 | n/a |
| GPU canvasClear | 0.192 | 0.192–0.192 | n/a |
| GPU computeLightVolume | 0.329 | 0.329–0.329 | n/a |
| GPU computeSunShadow | 0.035 | 0.035–0.035 | n/a |
| GPU computeVoxelAO | 0.015 | 0.015–0.015 | n/a |
| GPU computeVoxelAoPerAxis | 0.037 | 0.037–0.037 | n/a |
| GPU fbToScreen | 0.042 | 0.042–0.042 | n/a |
| GPU fogToTrixel | 0.013 | 0.013–0.013 | n/a |
| GPU guiToScreen | 0.140 | 0.140–0.140 | n/a |
| GPU lightingOverflow | 0.042 | 0.042–0.042 | n/a |
| GPU lightingToTrixel | 0.016 | 0.016–0.016 | n/a |
| GPU perAxisCellCompact | 0.092 | 0.092–0.092 | n/a |
| GPU perAxisSurfaceFb | 0.322 | 0.322–0.322 | n/a |
| GPU textToTrixel | 0.118 | 0.118–0.118 | n/a |
| GPU trixelToFb | 0.217 | 0.217–0.217 | n/a |
| GPU voxelCompact | 0.150 | 0.150–0.150 | n/a |
| GPU voxelPerAxisFinalize | 0.155 | 0.155–0.155 | n/a |
| GPU voxelPerAxisOverflow | 0.874 | 0.874–0.874 | n/a |
| GPU voxelPerAxisStore | 0.126 | 0.126–0.126 | n/a |
| GPU voxelSunFaces | 3.672 | 3.672–3.672 | n/a |
| input_to_present mean | 12.120 | 12.120–12.120 | n/a |
| input_to_present p99 | 17.540 | 17.540–17.540 | n/a |
| cursor_to_present mean | 8.008 | 8.008–8.008 | n/a |
| cursor_to_present p99 | 8.813 | 8.813–8.813 | n/a |
| frame_start_to_submit mean | 1.144 | 1.144–1.144 | n/a |
| frame_start_to_submit p99 | 1.413 | 1.413–1.413 | n/a |
| submit_to_present mean | 6.914 | 6.914–6.914 | n/a |
| submit_to_present p99 | 7.498 | 7.498–7.498 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 15 of each run excluded | 45 | 8.386 | 8.957 | 9.240 | 9.240 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.50 | 0.50–0.50 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 60 / 60 | 0 | 60 | 45.000 (0.000) | 5135 / 0 (60) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 45 / 45 | 1 | 0.00% (0-3) | 9=9 10=13 11=12 12=4 13=7 | 0.0004 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 40.111 | 40.111–40.111 | 43 | 2405.0 |
| bufferStagedBytes | 109826.756 | 109826.756–109826.756 | 2129068 | 5186284.0 |
| bufferStagedGpuCopies | 40.111 | 40.111–40.111 | 43 | 2405.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 28.156 | 28.156–28.156 | 33 | 1687.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 6.000 | 6.000–6.000 | 6 | 360.0 |
| draws | 11.000 | 11.000–11.000 | 11 | 660.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 734.9 | 734.9–734.9 |
