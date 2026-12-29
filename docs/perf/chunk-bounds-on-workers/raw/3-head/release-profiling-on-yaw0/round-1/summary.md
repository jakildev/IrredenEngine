| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 13.110 | 13.110–13.110 | n/a |
| frame p95 | 14.620 | 14.620–14.620 | n/a |
| frame p99 | 14.760 | 14.760–14.760 | n/a |
| steady frame avg | 13.340 | 13.340–13.340 | n/a |
| steady frame p95 | 14.640 | 14.640–14.640 | n/a |
| steady frame p99 | 14.760 | 14.760–14.760 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.015 | 0.015–0.015 | n/a |
| frame split RENDER | 2.614 | 2.614–2.614 | n/a |
| frame split GPU | 11.871 | 11.871–11.871 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -1.393 | -1.393–-1.393 | n/a |
| GPU frame commandBufferSpans | 11.871 | 11.871–11.871 | n/a |
| GPU frame envelope | 11.871 | 11.871–11.871 | n/a |
| GPU exclusive stage sum | 32.089 | 32.089–32.089 | n/a |
| GPU bakeSunShadowMap | 0.121 | 0.121–0.121 | n/a |
| GPU buildLightOcclusionGrid | 0.011 | 0.011–0.011 | n/a |
| GPU canvasClear | 0.127 | 0.127–0.127 | n/a |
| GPU cardinalSurfaceFb | 11.283 | 11.283–11.283 | n/a |
| GPU computeLightVolume | 0.293 | 0.293–0.293 | n/a |
| GPU computeSunShadow | 0.040 | 0.040–0.040 | n/a |
| GPU computeVoxelAO | 0.066 | 0.066–0.066 | n/a |
| GPU fbToScreen | 0.036 | 0.036–0.036 | n/a |
| GPU fogToTrixel | 0.012 | 0.012–0.012 | n/a |
| GPU guiToScreen | 0.103 | 0.103–0.103 | n/a |
| GPU lightingToTrixel | 0.034 | 0.034–0.034 | n/a |
| GPU textToTrixel | 0.111 | 0.111–0.111 | n/a |
| GPU trixelToFb | 9.173 | 9.173–9.173 | n/a |
| GPU voxelCardinalElect | 0.600 | 0.600–0.600 | n/a |
| GPU voxelCardinalOcclusion | 1.209 | 1.209–1.209 | n/a |
| GPU voxelCompact | 0.201 | 0.201–0.201 | n/a |
| GPU voxelStage1 | 4.789 | 4.789–4.789 | n/a |
| GPU voxelStage2 | 0.594 | 0.594–0.594 | n/a |
| GPU voxelSunFaces | 3.287 | 3.287–3.287 | n/a |
| input_to_present mean | 17.449 | 17.449–17.449 | n/a |
| input_to_present p99 | 31.099 | 31.099–31.099 | n/a |
| cursor_to_present mean | 14.808 | 14.808–14.808 | n/a |
| cursor_to_present p99 | 16.951 | 16.951–16.951 | n/a |
| frame_start_to_submit mean | 2.617 | 2.617–2.617 | n/a |
| frame_start_to_submit p99 | 3.523 | 3.523–3.523 | n/a |
| submit_to_present mean | 12.231 | 12.231–12.231 | n/a |
| submit_to_present p99 | 13.544 | 13.544–13.544 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 13.339 | 14.644 | 14.764 | 14.923 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.80 | 0.80–0.80 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 9=52 10=8 13=165 | 0.0001 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 5.062 | 5.062–5.062 | 8 | 1519.0 |
| bufferStagedBytes | 71839.396 | 71839.396–71839.396 | 2128572 | 21557028.0 |
| bufferStagedGpuCopies | 5.062 | 5.062–5.062 | 8 | 1519.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 13.040 | 13.040–13.040 | 17 | 3911.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 319.8 | 319.8–319.8 |
