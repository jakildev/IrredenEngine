| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 12.460 | 12.460–12.460 | n/a |
| frame p95 | 12.730 | 12.730–12.730 | n/a |
| frame p99 | 12.810 | 12.810–12.810 | n/a |
| steady frame avg | 12.560 | 12.560–12.560 | n/a |
| steady frame p95 | 12.740 | 12.740–12.740 | n/a |
| steady frame p99 | 12.810 | 12.810–12.810 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.015 | 0.015–0.015 | n/a |
| frame split RENDER | 2.745 | 2.745–2.745 | n/a |
| frame split GPU | 11.137 | 11.137–11.137 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -1.433 | -1.433–-1.433 | n/a |
| GPU frame commandBufferSpans | 11.137 | 11.137–11.137 | n/a |
| GPU frame envelope | 11.137 | 11.137–11.137 | n/a |
| GPU exclusive stage sum | 30.037 | 30.037–30.037 | n/a |
| GPU bakeSunShadowMap | 0.116 | 0.116–0.116 | n/a |
| GPU canvasClear | 0.124 | 0.124–0.124 | n/a |
| GPU cardinalSurfaceFb | 10.547 | 10.547–10.547 | n/a |
| GPU computeLightVolume | 0.277 | 0.277–0.277 | n/a |
| GPU computeSunShadow | 0.040 | 0.040–0.040 | n/a |
| GPU computeVoxelAO | 0.060 | 0.060–0.060 | n/a |
| GPU fbToScreen | 0.032 | 0.032–0.032 | n/a |
| GPU fogToTrixel | 0.012 | 0.012–0.012 | n/a |
| GPU guiToScreen | 0.094 | 0.094–0.094 | n/a |
| GPU lightingToTrixel | 0.033 | 0.033–0.033 | n/a |
| GPU textToTrixel | 0.106 | 0.106–0.106 | n/a |
| GPU trixelToFb | 8.578 | 8.578–8.578 | n/a |
| GPU voxelCardinalElect | 0.553 | 0.553–0.553 | n/a |
| GPU voxelCardinalOcclusion | 1.166 | 1.166–1.166 | n/a |
| GPU voxelCompact | 0.190 | 0.190–0.190 | n/a |
| GPU voxelStage1 | 4.414 | 4.414–4.414 | n/a |
| GPU voxelStage2 | 0.551 | 0.551–0.551 | n/a |
| GPU voxelSunFaces | 3.143 | 3.143–3.143 | n/a |
| input_to_present mean | 17.204 | 17.204–17.204 | n/a |
| input_to_present p99 | 27.290 | 27.290–27.290 | n/a |
| cursor_to_present mean | 14.119 | 14.119–14.119 | n/a |
| cursor_to_present p99 | 14.882 | 14.882–14.882 | n/a |
| frame_start_to_submit mean | 2.917 | 2.917–2.917 | n/a |
| frame_start_to_submit p99 | 3.191 | 3.191–3.191 | n/a |
| submit_to_present mean | 11.234 | 11.234–11.234 | n/a |
| submit_to_present p99 | 11.890 | 11.890–11.890 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 12.560 | 12.740 | 12.809 | 13.041 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.80 | 0.80–0.80 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 10=55 12=170 | 0.0003 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 5.000 | 5.000–5.000 | 5 | 1500.0 |
| bufferStagedBytes | 15776.000 | 15776.000–15776.000 | 15776 | 4732800.0 |
| bufferStagedGpuCopies | 5.000 | 5.000–5.000 | 5 | 1500.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 13.000 | 13.000–13.000 | 13 | 3900.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 319.8 | 319.8–319.8 |
