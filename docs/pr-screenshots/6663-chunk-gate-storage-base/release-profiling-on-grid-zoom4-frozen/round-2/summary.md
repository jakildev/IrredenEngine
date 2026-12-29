| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 8.360 | 8.360–8.360 | n/a |
| frame p95 | 9.050 | 9.050–9.050 | n/a |
| frame p99 | 9.260 | 9.260–9.260 | n/a |
| steady frame avg | 8.350 | 8.350–8.350 | n/a |
| steady frame p95 | 9.050 | 9.050–9.050 | n/a |
| steady frame p99 | 9.260 | 9.260–9.260 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.014 | 0.014–0.014 | n/a |
| frame split RENDER | 0.787 | 0.787–0.787 | n/a |
| frame split GPU | 7.083 | 7.083–7.083 | n/a |
| frame split Pacing | 4.157 | 4.157–4.157 | n/a |
| frame split Remainder | -3.679 | -3.679–-3.679 | n/a |
| GPU frame commandBufferSpans | 7.083 | 7.083–7.083 | n/a |
| GPU frame envelope | 7.083 | 7.083–7.083 | n/a |
| GPU exclusive stage sum | 7.408 | 7.408–7.408 | n/a |
| GPU bakeSunShadowMap | 0.002 | 0.002–0.002 | n/a |
| GPU buildLightOcclusionGrid | 0.016 | 0.016–0.016 | n/a |
| GPU canvasClear | 0.142 | 0.142–0.142 | n/a |
| GPU computeLightVolume | 0.250 | 0.250–0.250 | n/a |
| GPU computeSunShadow | 0.011 | 0.011–0.011 | n/a |
| GPU computeVoxelAO | 0.014 | 0.014–0.014 | n/a |
| GPU computeVoxelAoPerAxis | 0.034 | 0.034–0.034 | n/a |
| GPU fbToScreen | 0.028 | 0.028–0.028 | n/a |
| GPU fogToTrixel | 0.014 | 0.014–0.014 | n/a |
| GPU guiToScreen | 0.092 | 0.092–0.092 | n/a |
| GPU lightingOverflow | 0.032 | 0.032–0.032 | n/a |
| GPU lightingToTrixel | 0.016 | 0.016–0.016 | n/a |
| GPU perAxisCellCompact | 0.073 | 0.073–0.073 | n/a |
| GPU perAxisSurfaceFb | 0.579 | 0.579–0.579 | n/a |
| GPU textToTrixel | 0.118 | 0.118–0.118 | n/a |
| GPU trixelToFb | 0.300 | 0.300–0.300 | n/a |
| GPU voxelCompact | 0.188 | 0.188–0.188 | n/a |
| GPU voxelPerAxisFinalize | 0.529 | 0.529–0.529 | n/a |
| GPU voxelPerAxisOverflow | 2.255 | 2.255–2.255 | n/a |
| GPU voxelPerAxisStore | 0.298 | 0.298–0.298 | n/a |
| GPU voxelSunFaces | 2.416 | 2.416–2.416 | n/a |
| input_to_present mean | 12.288 | 12.288–12.288 | n/a |
| input_to_present p99 | 17.594 | 17.594–17.594 | n/a |
| cursor_to_present mean | 8.037 | 8.037–8.037 | n/a |
| cursor_to_present p99 | 8.880 | 8.880–8.880 | n/a |
| frame_start_to_submit mean | 0.844 | 0.844–0.844 | n/a |
| frame_start_to_submit p99 | 1.469 | 1.469–1.469 | n/a |
| submit_to_present mean | 7.232 | 7.232–7.232 | n/a |
| submit_to_present p99 | 8.008 | 8.008–8.008 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 15 of each run excluded | 45 | 8.353 | 9.045 | 9.259 | 9.259 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.50 | 0.50–0.50 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 60 / 60 | 0 | 60 | 45.000 (0.000) | 51719 / 0 (60) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 45 / 45 | 1 | 0.00% (0-3) | 4=13 5=8 6=10 7=6 8=8 | 0.0003 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 43.956 | 43.956–43.956 | 46 | 2623.0 |
| bufferStagedBytes | 719890.756 | 719890.756–719890.756 | 2129116 | 32639884.0 |
| bufferStagedGpuCopies | 43.956 | 43.956–43.956 | 46 | 2623.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 29.533 | 29.533–29.533 | 35 | 1749.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 5.978 | 5.978–5.978 | 6 | 359.0 |
| draws | 11.000 | 11.000–11.000 | 11 | 660.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 734.9 | 734.9–734.9 |
