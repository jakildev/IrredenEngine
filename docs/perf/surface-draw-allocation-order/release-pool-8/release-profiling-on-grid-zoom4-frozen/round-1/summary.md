| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 8.540 | 8.540–8.540 | n/a |
| frame p95 | 9.080 | 9.080–9.080 | n/a |
| frame p99 | 9.160 | 9.160–9.160 | n/a |
| steady frame avg | 8.460 | 8.460–8.460 | n/a |
| steady frame p95 | 8.940 | 8.940–8.940 | n/a |
| steady frame p99 | 9.150 | 9.150–9.150 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.015 | 0.015–0.015 | n/a |
| frame split RENDER | 1.039 | 1.039–1.039 | n/a |
| frame split GPU | 7.310 | 7.310–7.310 | n/a |
| frame split Pacing | 3.812 | 3.812–3.812 | n/a |
| frame split Remainder | -3.639 | -3.639–-3.639 | n/a |
| GPU frame commandBufferSpans | 7.310 | 7.310–7.310 | n/a |
| GPU frame envelope | 7.310 | 7.310–7.310 | n/a |
| GPU exclusive stage sum | 7.695 | 7.695–7.695 | n/a |
| GPU bakeSunShadowMap | 0.064 | 0.064–0.064 | n/a |
| GPU buildLightOcclusionGrid | 0.017 | 0.017–0.017 | n/a |
| GPU canvasClear | 0.139 | 0.139–0.139 | n/a |
| GPU computeLightVolume | 0.256 | 0.256–0.256 | n/a |
| GPU computeSunShadow | 0.027 | 0.027–0.027 | n/a |
| GPU computeVoxelAO | 0.013 | 0.013–0.013 | n/a |
| GPU computeVoxelAoPerAxis | 0.040 | 0.040–0.040 | n/a |
| GPU fbToScreen | 0.028 | 0.028–0.028 | n/a |
| GPU fogToTrixel | 0.016 | 0.016–0.016 | n/a |
| GPU guiToScreen | 0.093 | 0.093–0.093 | n/a |
| GPU lightingOverflow | 0.034 | 0.034–0.034 | n/a |
| GPU lightingToTrixel | 0.015 | 0.015–0.015 | n/a |
| GPU perAxisCellCompact | 0.075 | 0.075–0.075 | n/a |
| GPU perAxisSurfaceFb | 0.580 | 0.580–0.580 | n/a |
| GPU textToTrixel | 0.121 | 0.121–0.121 | n/a |
| GPU trixelToFb | 0.375 | 0.375–0.375 | n/a |
| GPU voxelCompact | 0.204 | 0.204–0.204 | n/a |
| GPU voxelPerAxisFinalize | 0.553 | 0.553–0.553 | n/a |
| GPU voxelPerAxisOverflow | 2.267 | 2.267–2.267 | n/a |
| GPU voxelPerAxisStore | 0.288 | 0.288–0.288 | n/a |
| GPU voxelSunFaces | 2.492 | 2.492–2.492 | n/a |
| input_to_present mean | 12.834 | 12.834–12.834 | n/a |
| input_to_present p99 | 17.690 | 17.690–17.690 | n/a |
| cursor_to_present mean | 8.514 | 8.514–8.514 | n/a |
| cursor_to_present p99 | 9.534 | 9.534–9.534 | n/a |
| frame_start_to_submit mean | 1.145 | 1.145–1.145 | n/a |
| frame_start_to_submit p99 | 1.890 | 1.890–1.890 | n/a |
| submit_to_present mean | 7.414 | 7.414–7.414 | n/a |
| submit_to_present p99 | 8.421 | 8.421–8.421 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 15 of each run excluded | 45 | 8.457 | 8.944 | 9.154 | 9.154 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.50 | 0.50–0.50 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 60 / 60 | 0 | 60 | 45.000 (0.000) | 51719 / 0 (60) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 45 / 45 | 1 | 0.00% (0-3) | 4=9 5=7 6=6 7=8 8=15 | 0.0004 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 44.022 | 44.022–44.022 | 46 | 2626.0 |
| bufferStagedBytes | 812750.933 | 812750.933–812750.933 | 2129116 | 36818592.0 |
| bufferStagedGpuCopies | 44.022 | 44.022–44.022 | 46 | 2626.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 29.667 | 29.667–29.667 | 35 | 1755.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 5.911 | 5.911–5.911 | 6 | 356.0 |
| draws | 11.000 | 11.000–11.000 | 11 | 660.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 734.9 | 734.9–734.9 |
