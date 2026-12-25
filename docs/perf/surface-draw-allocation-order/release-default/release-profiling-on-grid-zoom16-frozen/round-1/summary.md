| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 8.360 | 8.360–8.360 | n/a |
| frame p95 | 8.910 | 8.910–8.910 | n/a |
| frame p99 | 9.050 | 9.050–9.050 | n/a |
| steady frame avg | 8.380 | 8.380–8.380 | n/a |
| steady frame p95 | 8.910 | 8.910–8.910 | n/a |
| steady frame p99 | 9.050 | 9.050–9.050 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.016 | 0.016–0.016 | n/a |
| frame split RENDER | 1.012 | 1.012–1.012 | n/a |
| frame split GPU | 6.113 | 6.113–6.113 | n/a |
| frame split Pacing | 4.169 | 4.169–4.169 | n/a |
| frame split Remainder | -2.948 | -2.948–-2.948 | n/a |
| GPU frame commandBufferSpans | 6.113 | 6.113–6.113 | n/a |
| GPU frame envelope | 6.113 | 6.113–6.113 | n/a |
| GPU exclusive stage sum | 6.093 | 6.093–6.093 | n/a |
| GPU bakeSunShadowMap | 0.131 | 0.131–0.131 | n/a |
| GPU canvasClear | 0.174 | 0.174–0.174 | n/a |
| GPU computeLightVolume | 0.322 | 0.322–0.322 | n/a |
| GPU computeSunShadow | 0.034 | 0.034–0.034 | n/a |
| GPU computeVoxelAO | 0.014 | 0.014–0.014 | n/a |
| GPU computeVoxelAoPerAxis | 0.041 | 0.041–0.041 | n/a |
| GPU fbToScreen | 0.039 | 0.039–0.039 | n/a |
| GPU fogToTrixel | 0.013 | 0.013–0.013 | n/a |
| GPU guiToScreen | 0.130 | 0.130–0.130 | n/a |
| GPU lightingOverflow | 0.040 | 0.040–0.040 | n/a |
| GPU lightingToTrixel | 0.016 | 0.016–0.016 | n/a |
| GPU perAxisCellCompact | 0.090 | 0.090–0.090 | n/a |
| GPU perAxisSurfaceFb | 0.311 | 0.311–0.311 | n/a |
| GPU textToTrixel | 0.119 | 0.119–0.119 | n/a |
| GPU trixelToFb | 0.287 | 0.287–0.287 | n/a |
| GPU voxelCompact | 0.131 | 0.131–0.131 | n/a |
| GPU voxelPerAxisFinalize | 0.134 | 0.134–0.134 | n/a |
| GPU voxelPerAxisOverflow | 0.778 | 0.778–0.778 | n/a |
| GPU voxelPerAxisStore | 0.115 | 0.115–0.115 | n/a |
| GPU voxelSunFaces | 3.171 | 3.171–3.171 | n/a |
| input_to_present mean | 11.975 | 11.975–11.975 | n/a |
| input_to_present p99 | 17.190 | 17.190–17.190 | n/a |
| cursor_to_present mean | 7.695 | 7.695–7.695 | n/a |
| cursor_to_present p99 | 8.838 | 8.838–8.838 | n/a |
| frame_start_to_submit mean | 1.077 | 1.077–1.077 | n/a |
| frame_start_to_submit p99 | 1.235 | 1.235–1.235 | n/a |
| submit_to_present mean | 6.664 | 6.664–6.664 | n/a |
| submit_to_present p99 | 7.813 | 7.813–7.813 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 15 of each run excluded | 45 | 8.376 | 8.907 | 9.051 | 9.051 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.50 | 0.50–0.50 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 60 / 60 | 0 | 60 | 45.000 (0.000) | 5135 / 0 (60) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 45 / 45 | 1 | 0.00% (0-3) | 4=6 5=6 6=4 7=7 8=1 9=5 10=6 11=4 12=3 13=3 | 0.0004 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 40.000 | 40.000–40.000 | 40 | 2400.0 |
| bufferStagedBytes | 16272.000 | 16272.000–16272.000 | 16272 | 976320.0 |
| bufferStagedGpuCopies | 40.000 | 40.000–40.000 | 40 | 2400.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 28.000 | 28.000–28.000 | 28 | 1680.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 6.000 | 6.000–6.000 | 6 | 360.0 |
| draws | 11.000 | 11.000–11.000 | 11 | 660.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 741.4 | 741.4–741.4 |
