| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 17.130 | 17.130–17.130 | n/a |
| frame p95 | 20.690 | 20.690–20.690 | n/a |
| frame p99 | 27.540 | 27.540–27.540 | n/a |
| steady frame avg | 15.430 | 15.430–15.430 | n/a |
| steady frame p95 | 16.070 | 16.070–16.070 | n/a |
| steady frame p99 | 16.370 | 16.370–16.370 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 4.097 | 4.097–4.097 | n/a |
| frame split RENDER | 4.227 | 4.227–4.227 | n/a |
| frame split GPU | 11.388 | 11.388–11.388 | n/a |
| frame split Pacing | 0.002 | 0.002–0.002 | n/a |
| frame split Remainder | -2.587 | -2.587–-2.587 | n/a |
| GPU frame commandBufferSpans | 11.388 | 11.388–11.388 | n/a |
| GPU frame envelope | 11.388 | 11.388–11.388 | n/a |
| GPU exclusive stage sum | 31.314 | 31.314–31.314 | n/a |
| GPU bakeSunShadowMap | 0.140 | 0.140–0.140 | n/a |
| GPU buildLightOcclusionGrid | 0.018 | 0.018–0.018 | n/a |
| GPU canvasClear | 0.126 | 0.126–0.126 | n/a |
| GPU cardinalSurfaceFb | 11.121 | 11.121–11.121 | n/a |
| GPU computeLightVolume | 0.301 | 0.301–0.301 | n/a |
| GPU computeSunShadow | 0.042 | 0.042–0.042 | n/a |
| GPU computeVoxelAO | 0.062 | 0.062–0.062 | n/a |
| GPU fbToScreen | 0.035 | 0.035–0.035 | n/a |
| GPU fogToTrixel | 0.012 | 0.012–0.012 | n/a |
| GPU guiToScreen | 0.098 | 0.098–0.098 | n/a |
| GPU lightingToTrixel | 0.038 | 0.038–0.038 | n/a |
| GPU textToTrixel | 0.118 | 0.118–0.118 | n/a |
| GPU trixelToFb | 9.070 | 9.070–9.070 | n/a |
| GPU voxelCardinalElect | 0.588 | 0.588–0.588 | n/a |
| GPU voxelCardinalOcclusion | 1.172 | 1.172–1.172 | n/a |
| GPU voxelCompact | 0.184 | 0.184–0.184 | n/a |
| GPU voxelStage1 | 4.441 | 4.441–4.441 | n/a |
| GPU voxelStage2 | 0.569 | 0.569–0.569 | n/a |
| GPU voxelSunFaces | 3.178 | 3.178–3.178 | n/a |
| input_to_present mean | 20.977 | 20.977–20.977 | n/a |
| input_to_present p99 | 31.640 | 31.640–31.640 | n/a |
| cursor_to_present mean | 15.991 | 15.991–15.991 | n/a |
| cursor_to_present p99 | 16.738 | 16.738–16.738 | n/a |
| frame_start_to_submit mean | 8.027 | 8.027–8.027 | n/a |
| frame_start_to_submit p99 | 8.982 | 8.982–8.982 | n/a |
| submit_to_present mean | 11.805 | 11.805–11.805 | n/a |
| submit_to_present p99 | 12.251 | 12.251–12.251 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 15.430 | 16.070 | 16.374 | 16.924 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.00 | 1.00–1.00 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 4=20 5=15 6=22 7=17 8=15 9=19 10=32 11=27 12=40 13=18 | 0.0007 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 3 | 5.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 41943040 | 62914560.0 |
| bufferStagedPatches | 6.227 | 6.227–6.227 | 9 | 1863.0 |
| bufferStagedBytes | 16156877.920 | 16156877.920–16156877.920 | 36140776 | 4862718840.0 |
| bufferStagedGpuCopies | 9.573 | 9.573–9.573 | 14 | 2635.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 13.453 | 13.453–13.453 | 19 | 4020.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.924 | 3.924–3.924 | 4 | 1180.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 335.8 | 335.8–335.8 |
