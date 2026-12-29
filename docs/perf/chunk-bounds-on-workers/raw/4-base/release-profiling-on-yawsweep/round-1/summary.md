| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 11.180 | 11.180–11.180 | n/a |
| frame p95 | 12.290 | 12.290–12.290 | n/a |
| frame p99 | 13.250 | 13.250–13.250 | n/a |
| steady frame avg | 11.360 | 11.360–11.360 | n/a |
| steady frame p95 | 12.410 | 12.410–12.410 | n/a |
| steady frame p99 | 13.250 | 13.250–13.250 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.015 | 0.015–0.015 | n/a |
| frame split RENDER | 2.499 | 2.499–2.499 | n/a |
| frame split GPU | 9.862 | 9.862–9.862 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -1.201 | -1.201–-1.201 | n/a |
| GPU frame commandBufferSpans | 9.862 | 9.862–9.862 | n/a |
| GPU frame envelope | 9.862 | 9.862–9.862 | n/a |
| GPU exclusive stage sum | 30.368 | 30.368–30.368 | n/a |
| GPU bakeSunShadowMap | 0.102 | 0.102–0.102 | n/a |
| GPU buildLightOcclusionGrid | 0.014 | 0.014–0.014 | n/a |
| GPU canvasClear | 0.134 | 0.134–0.134 | n/a |
| GPU cardinalSurfaceFb | 12.449 | 12.449–12.449 | n/a |
| GPU computeLightVolume | 0.261 | 0.261–0.261 | n/a |
| GPU computeSunShadow | 0.030 | 0.030–0.030 | n/a |
| GPU computeVoxelAO | 0.016 | 0.016–0.016 | n/a |
| GPU computeVoxelAoPerAxis | 0.040 | 0.040–0.040 | n/a |
| GPU fbToScreen | 0.029 | 0.029–0.029 | n/a |
| GPU fogToTrixel | 0.015 | 0.015–0.015 | n/a |
| GPU guiToScreen | 0.093 | 0.093–0.093 | n/a |
| GPU lightingOverflow | 0.036 | 0.036–0.036 | n/a |
| GPU lightingToTrixel | 0.014 | 0.014–0.014 | n/a |
| GPU perAxisCellCompact | 0.076 | 0.076–0.076 | n/a |
| GPU perAxisSurfaceFb | 1.949 | 1.949–1.949 | n/a |
| GPU textToTrixel | 0.119 | 0.119–0.119 | n/a |
| GPU trixelToFb | 0.451 | 0.451–0.451 | n/a |
| GPU voxelCardinalElect | 0.578 | 0.578–0.578 | n/a |
| GPU voxelCardinalOcclusion | 1.186 | 1.186–1.186 | n/a |
| GPU voxelCompact | 0.201 | 0.201–0.201 | n/a |
| GPU voxelPerAxisFinalize | 0.562 | 0.562–0.562 | n/a |
| GPU voxelPerAxisOverflow | 2.368 | 2.368–2.368 | n/a |
| GPU voxelPerAxisStore | 0.294 | 0.294–0.294 | n/a |
| GPU voxelStage1 | 5.328 | 5.328–5.328 | n/a |
| GPU voxelStage2 | 0.560 | 0.560–0.560 | n/a |
| GPU voxelSunFaces | 3.466 | 3.466–3.466 | n/a |
| input_to_present mean | 16.310 | 16.310–16.310 | n/a |
| input_to_present p99 | 26.262 | 26.262–26.262 | n/a |
| cursor_to_present mean | 12.723 | 12.723–12.723 | n/a |
| cursor_to_present p99 | 16.142 | 16.142–16.142 | n/a |
| frame_start_to_submit mean | 2.580 | 2.580–2.580 | n/a |
| frame_start_to_submit p99 | 4.678 | 4.678–4.678 | n/a |
| submit_to_present mean | 10.181 | 10.181–10.181 | n/a |
| submit_to_present p99 | 12.132 | 12.132–12.132 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 11.360 | 12.405 | 13.245 | 13.781 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.70 | 0.70–0.70 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (358.800) | 103760 / 0 (296) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 4=53 5=23 8=19 9=38 10=67 11=22 12=1 13=2 | 0.0001 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 43.289 | 43.289–43.289 | 46 | 12977.0 |
| bufferStagedBytes | 634746.542 | 634746.542–634746.542 | 2129116 | 182009244.0 |
| bufferStagedGpuCopies | 43.289 | 43.289–43.289 | 46 | 12977.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 29.058 | 29.058–29.058 | 35 | 8705.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 5.893 | 5.893–5.893 | 6 | 1769.0 |
| draws | 10.907 | 10.907–10.907 | 11 | 3272.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 746.9 | 746.9–746.9 |
