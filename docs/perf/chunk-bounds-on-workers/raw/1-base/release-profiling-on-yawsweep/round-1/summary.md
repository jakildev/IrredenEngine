| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 11.760 | 11.760–11.760 | n/a |
| frame p95 | 12.910 | 12.910–12.910 | n/a |
| frame p99 | 13.760 | 13.760–13.760 | n/a |
| steady frame avg | 12.000 | 12.000–12.000 | n/a |
| steady frame p95 | 13.000 | 13.000–13.000 | n/a |
| steady frame p99 | 13.760 | 13.760–13.760 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.014 | 0.014–0.014 | n/a |
| frame split RENDER | 3.127 | 3.127–3.127 | n/a |
| frame split GPU | 10.108 | 10.108–10.108 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -1.485 | -1.485–-1.485 | n/a |
| GPU frame commandBufferSpans | 10.108 | 10.108–10.108 | n/a |
| GPU frame envelope | 10.108 | 10.108–10.108 | n/a |
| GPU exclusive stage sum | 28.615 | 28.615–28.615 | n/a |
| GPU bakeSunShadowMap | 0.101 | 0.101–0.101 | n/a |
| GPU buildLightOcclusionGrid | 0.017 | 0.017–0.017 | n/a |
| GPU canvasClear | 0.140 | 0.140–0.140 | n/a |
| GPU cardinalSurfaceFb | 11.033 | 11.033–11.033 | n/a |
| GPU computeLightVolume | 0.259 | 0.259–0.259 | n/a |
| GPU computeSunShadow | 0.029 | 0.029–0.029 | n/a |
| GPU computeVoxelAO | 0.017 | 0.017–0.017 | n/a |
| GPU computeVoxelAoPerAxis | 0.037 | 0.037–0.037 | n/a |
| GPU fbToScreen | 0.029 | 0.029–0.029 | n/a |
| GPU fogToTrixel | 0.015 | 0.015–0.015 | n/a |
| GPU guiToScreen | 0.092 | 0.092–0.092 | n/a |
| GPU lightingOverflow | 0.035 | 0.035–0.035 | n/a |
| GPU lightingToTrixel | 0.014 | 0.014–0.014 | n/a |
| GPU perAxisCellCompact | 0.089 | 0.089–0.089 | n/a |
| GPU perAxisSurfaceFb | 1.949 | 1.949–1.949 | n/a |
| GPU textToTrixel | 0.119 | 0.119–0.119 | n/a |
| GPU trixelToFb | 0.428 | 0.428–0.428 | n/a |
| GPU voxelCardinalElect | 0.577 | 0.577–0.577 | n/a |
| GPU voxelCardinalOcclusion | 1.175 | 1.175–1.175 | n/a |
| GPU voxelCompact | 0.202 | 0.202–0.202 | n/a |
| GPU voxelPerAxisFinalize | 0.569 | 0.569–0.569 | n/a |
| GPU voxelPerAxisOverflow | 2.392 | 2.392–2.392 | n/a |
| GPU voxelPerAxisStore | 0.294 | 0.294–0.294 | n/a |
| GPU voxelStage1 | 4.948 | 4.948–4.948 | n/a |
| GPU voxelStage2 | 0.560 | 0.560–0.560 | n/a |
| GPU voxelSunFaces | 3.493 | 3.493–3.493 | n/a |
| input_to_present mean | 17.063 | 17.063–17.063 | n/a |
| input_to_present p99 | 28.408 | 28.408–28.408 | n/a |
| cursor_to_present mean | 13.720 | 13.720–13.720 | n/a |
| cursor_to_present p99 | 17.251 | 17.251–17.251 | n/a |
| frame_start_to_submit mean | 3.235 | 3.235–3.235 | n/a |
| frame_start_to_submit p99 | 5.721 | 5.721–5.721 | n/a |
| submit_to_present mean | 10.519 | 10.519–10.519 | n/a |
| submit_to_present p99 | 12.747 | 12.747–12.747 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 11.999 | 12.996 | 13.756 | 14.969 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.70 | 0.70–0.70 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (358.800) | 103760 / 0 (296) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 9=82 10=97 11=46 | 0.0002 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 43.102 | 43.102–43.102 | 46 | 12931.0 |
| bufferStagedBytes | 494101.849 | 494101.849–494101.849 | 2129116 | 150301676.0 |
| bufferStagedGpuCopies | 43.102 | 43.102–43.102 | 46 | 12931.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 28.742 | 28.742–28.742 | 35 | 8614.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 5.916 | 5.916–5.916 | 6 | 1778.0 |
| draws | 10.907 | 10.907–10.907 | 11 | 3272.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 746.9 | 746.9–746.9 |
