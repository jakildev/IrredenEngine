| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 8.330 | 8.330–8.330 | n/a |
| frame p95 | 8.730 | 8.730–8.730 | n/a |
| frame p99 | 9.240 | 9.240–9.240 | n/a |
| steady frame avg | 8.340 | 8.340–8.340 | n/a |
| steady frame p95 | 8.730 | 8.730–8.730 | n/a |
| steady frame p99 | 9.240 | 9.240–9.240 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.022 | 0.022–0.022 | n/a |
| frame split RENDER | 1.654 | 1.654–1.654 | n/a |
| frame split GPU | 5.895 | 5.895–5.895 | n/a |
| frame split Pacing | 3.417 | 3.417–3.417 | n/a |
| frame split Remainder | -2.654 | -2.654–-2.654 | n/a |
| GPU frame commandBufferSpans | 5.895 | 5.895–5.895 | n/a |
| GPU frame envelope | 5.895 | 5.895–5.895 | n/a |
| GPU exclusive stage sum | 5.562 | 5.562–5.562 | n/a |
| GPU bakeSunShadowMap | 0.003 | 0.003–0.003 | n/a |
| GPU buildLightOcclusionGrid | 0.023 | 0.023–0.023 | n/a |
| GPU canvasClear | 0.161 | 0.161–0.161 | n/a |
| GPU computeLightVolume | 0.239 | 0.239–0.239 | n/a |
| GPU computeSunShadow | 0.010 | 0.010–0.010 | n/a |
| GPU computeVoxelAO | 0.015 | 0.015–0.015 | n/a |
| GPU computeVoxelAoPerAxis | 0.039 | 0.039–0.039 | n/a |
| GPU fbToScreen | 0.031 | 0.031–0.031 | n/a |
| GPU fogToTrixel | 0.014 | 0.014–0.014 | n/a |
| GPU guiToScreen | 0.097 | 0.097–0.097 | n/a |
| GPU lightingOverflow | 0.022 | 0.022–0.022 | n/a |
| GPU lightingToTrixel | 0.016 | 0.016–0.016 | n/a |
| GPU perAxisCellCompact | 0.074 | 0.074–0.074 | n/a |
| GPU perAxisSurfaceFb | 0.224 | 0.224–0.224 | n/a |
| GPU textToTrixel | 0.089 | 0.089–0.089 | n/a |
| GPU trixelToFb | 0.086 | 0.086–0.086 | n/a |
| GPU voxelCompact | 0.237 | 0.237–0.237 | n/a |
| GPU voxelPerAxisFinalize | 0.210 | 0.210–0.210 | n/a |
| GPU voxelPerAxisOverflow | 0.692 | 0.692–0.692 | n/a |
| GPU voxelPerAxisStore | 0.154 | 0.154–0.154 | n/a |
| GPU voxelSunFaces | 3.126 | 3.126–3.126 | n/a |
| input_to_present mean | 12.589 | 12.589–12.589 | n/a |
| input_to_present p99 | 18.461 | 18.461–18.461 | n/a |
| cursor_to_present mean | 8.450 | 8.450–8.450 | n/a |
| cursor_to_present p99 | 12.730 | 12.730–12.730 | n/a |
| frame_start_to_submit mean | 2.050 | 2.050–2.050 | n/a |
| frame_start_to_submit p99 | 5.007 | 5.007–5.007 | n/a |
| submit_to_present mean | 6.472 | 6.472–6.472 | n/a |
| submit_to_present p99 | 8.334 | 8.334–8.334 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 15 of each run excluded | 45 | 8.336 | 8.733 | 9.236 | 9.236 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.50 | 0.50–0.50 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 60 / 60 | 0 | 60 | 45.000 (0.000) | 5135 / 0 (60) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 45 / 45 | 1 | 40.00% (0-3) | 0=3 1=5 2=5 3=5 9=6 10=16 11=1 12=4 | 0.0003 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 43.822 | 43.822–43.822 | 46 | 2617.0 |
| bufferStagedBytes | 671897.867 | 671897.867–671897.867 | 2129116 | 30480204.0 |
| bufferStagedGpuCopies | 43.822 | 43.822–43.822 | 46 | 2617.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 29.333 | 29.333–29.333 | 35 | 1740.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 5.933 | 5.933–5.933 | 6 | 357.0 |
| draws | 11.000 | 11.000–11.000 | 11 | 660.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 734.9 | 734.9–734.9 |
