| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 8.860 | 8.860–8.860 | n/a |
| frame p95 | 9.820 | 9.820–9.820 | n/a |
| frame p99 | 10.040 | 10.040–10.040 | n/a |
| steady frame avg | 8.780 | 8.780–8.780 | n/a |
| steady frame p95 | 9.820 | 9.820–9.820 | n/a |
| steady frame p99 | 10.040 | 10.040–10.040 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.016 | 0.016–0.016 | n/a |
| frame split RENDER | 2.115 | 2.115–2.115 | n/a |
| frame split GPU | 6.307 | 6.307–6.307 | n/a |
| frame split Pacing | 2.963 | 2.963–2.963 | n/a |
| frame split Remainder | -2.543 | -2.543–-2.543 | n/a |
| GPU frame commandBufferSpans | 6.307 | 6.307–6.307 | n/a |
| GPU frame envelope | 6.307 | 6.307–6.307 | n/a |
| GPU exclusive stage sum | 6.566 | 6.566–6.566 | n/a |
| GPU bakeSunShadowMap | 0.065 | 0.065–0.065 | n/a |
| GPU buildLightOcclusionGrid | 0.016 | 0.016–0.016 | n/a |
| GPU canvasClear | 0.149 | 0.149–0.149 | n/a |
| GPU computeLightVolume | 0.291 | 0.291–0.291 | n/a |
| GPU computeSunShadow | 0.032 | 0.032–0.032 | n/a |
| GPU computeVoxelAO | 0.014 | 0.014–0.014 | n/a |
| GPU computeVoxelAoPerAxis | 0.033 | 0.033–0.033 | n/a |
| GPU fbToScreen | 0.034 | 0.034–0.034 | n/a |
| GPU fogToTrixel | 0.012 | 0.012–0.012 | n/a |
| GPU guiToScreen | 0.114 | 0.114–0.114 | n/a |
| GPU lightingOverflow | 0.037 | 0.037–0.037 | n/a |
| GPU lightingToTrixel | 0.022 | 0.022–0.022 | n/a |
| GPU perAxisCellCompact | 0.079 | 0.079–0.079 | n/a |
| GPU perAxisSurfaceFb | 0.279 | 0.279–0.279 | n/a |
| GPU textToTrixel | 0.119 | 0.119–0.119 | n/a |
| GPU trixelToFb | 0.221 | 0.221–0.221 | n/a |
| GPU voxelCompact | 0.204 | 0.204–0.204 | n/a |
| GPU voxelPerAxisFinalize | 0.211 | 0.211–0.211 | n/a |
| GPU voxelPerAxisOverflow | 0.762 | 0.762–0.762 | n/a |
| GPU voxelPerAxisStore | 0.165 | 0.165–0.165 | n/a |
| GPU voxelSunFaces | 3.710 | 3.710–3.710 | n/a |
| input_to_present mean | 12.824 | 12.824–12.824 | n/a |
| input_to_present p99 | 19.736 | 19.736–19.736 | n/a |
| cursor_to_present mean | 8.798 | 8.798–8.798 | n/a |
| cursor_to_present p99 | 10.076 | 10.076–10.076 | n/a |
| frame_start_to_submit mean | 2.183 | 2.183–2.183 | n/a |
| frame_start_to_submit p99 | 2.375 | 2.375–2.375 | n/a |
| submit_to_present mean | 6.664 | 6.664–6.664 | n/a |
| submit_to_present p99 | 8.052 | 8.052–8.052 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 15 of each run excluded | 45 | 8.784 | 9.824 | 10.041 | 10.041 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.50 | 0.50–0.50 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 60 / 60 | 0 | 60 | 45.000 (0.000) | 5135 / 0 (60) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 45 / 45 | 1 | 0.00% (0-3) | 4=4 5=9 6=10 7=10 8=6 9=1 10=2 11=2 12=1 | 0.0003 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 43.089 | 43.089–43.089 | 45 | 2584.0 |
| bufferStagedBytes | 109527.467 | 109527.467–109527.467 | 2113488 | 5173536.0 |
| bufferStagedGpuCopies | 43.089 | 43.089–43.089 | 45 | 2584.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 28.089 | 28.089–28.089 | 30 | 1684.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 6.000 | 6.000–6.000 | 6 | 360.0 |
| draws | 11.000 | 11.000–11.000 | 11 | 660.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 734.9 | 734.9–734.9 |
