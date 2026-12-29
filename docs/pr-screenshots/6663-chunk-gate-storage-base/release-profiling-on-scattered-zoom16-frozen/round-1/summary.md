| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 8.720 | 8.720–8.720 | n/a |
| frame p95 | 11.180 | 11.180–11.180 | n/a |
| frame p99 | 12.850 | 12.850–12.850 | n/a |
| steady frame avg | 8.850 | 8.850–8.850 | n/a |
| steady frame p95 | 11.180 | 11.180–11.180 | n/a |
| steady frame p99 | 12.850 | 12.850–12.850 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.034 | 0.034–0.034 | n/a |
| frame split RENDER | 2.291 | 2.291–2.291 | n/a |
| frame split GPU | 6.026 | 6.026–6.026 | n/a |
| frame split Pacing | 2.830 | 2.830–2.830 | n/a |
| frame split Remainder | -2.457 | -2.457–-2.457 | n/a |
| GPU frame commandBufferSpans | 6.026 | 6.026–6.026 | n/a |
| GPU frame envelope | 6.026 | 6.026–6.026 | n/a |
| GPU exclusive stage sum | 5.832 | 5.832–5.832 | n/a |
| GPU bakeSunShadowMap | 0.002 | 0.002–0.002 | n/a |
| GPU buildLightOcclusionGrid | 0.017 | 0.017–0.017 | n/a |
| GPU canvasClear | 0.136 | 0.136–0.136 | n/a |
| GPU computeLightVolume | 0.248 | 0.248–0.248 | n/a |
| GPU computeSunShadow | 0.011 | 0.011–0.011 | n/a |
| GPU computeVoxelAO | 0.015 | 0.015–0.015 | n/a |
| GPU computeVoxelAoPerAxis | 0.038 | 0.038–0.038 | n/a |
| GPU fbToScreen | 0.032 | 0.032–0.032 | n/a |
| GPU fogToTrixel | 0.015 | 0.015–0.015 | n/a |
| GPU guiToScreen | 0.107 | 0.107–0.107 | n/a |
| GPU lightingOverflow | 0.022 | 0.022–0.022 | n/a |
| GPU lightingToTrixel | 0.014 | 0.014–0.014 | n/a |
| GPU perAxisCellCompact | 0.080 | 0.080–0.080 | n/a |
| GPU perAxisSurfaceFb | 0.242 | 0.242–0.242 | n/a |
| GPU textToTrixel | 0.081 | 0.081–0.081 | n/a |
| GPU trixelToFb | 0.147 | 0.147–0.147 | n/a |
| GPU voxelCompact | 0.230 | 0.230–0.230 | n/a |
| GPU voxelPerAxisFinalize | 0.200 | 0.200–0.200 | n/a |
| GPU voxelPerAxisOverflow | 0.699 | 0.699–0.699 | n/a |
| GPU voxelPerAxisStore | 0.148 | 0.148–0.148 | n/a |
| GPU voxelSunFaces | 3.349 | 3.349–3.349 | n/a |
| input_to_present mean | 13.563 | 13.563–13.563 | n/a |
| input_to_present p99 | 22.206 | 22.206–22.206 | n/a |
| cursor_to_present mean | 9.467 | 9.467–9.467 | n/a |
| cursor_to_present p99 | 12.455 | 12.455–12.455 | n/a |
| frame_start_to_submit mean | 2.916 | 2.916–2.916 | n/a |
| frame_start_to_submit p99 | 4.627 | 4.627–4.627 | n/a |
| submit_to_present mean | 6.656 | 6.656–6.656 | n/a |
| submit_to_present p99 | 8.455 | 8.455–8.455 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 15 of each run excluded | 45 | 8.850 | 11.185 | 12.855 | 12.855 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.50 | 0.50–0.50 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 60 / 60 | 0 | 60 | 45.000 (0.000) | 5135 / 0 (60) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 45 / 45 | 1 | 100.00% (0-3) | 0=13 1=14 2=11 3=7 | 0.0005 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 44.467 | 44.467–44.467 | 46 | 2646.0 |
| bufferStagedBytes | 1141060.800 | 1141060.800–1141060.800 | 2129116 | 51592536.0 |
| bufferStagedGpuCopies | 44.467 | 44.467–44.467 | 46 | 2646.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 30.200 | 30.200–30.200 | 35 | 1779.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 5.978 | 5.978–5.978 | 6 | 359.0 |
| draws | 11.000 | 11.000–11.000 | 11 | 660.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 734.9 | 734.9–734.9 |
