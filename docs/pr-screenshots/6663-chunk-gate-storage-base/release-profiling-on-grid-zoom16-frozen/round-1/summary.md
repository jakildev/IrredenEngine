| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 8.350 | 8.350–8.350 | n/a |
| frame p95 | 9.100 | 9.100–9.100 | n/a |
| frame p99 | 9.220 | 9.220–9.220 | n/a |
| steady frame avg | 8.350 | 8.350–8.350 | n/a |
| steady frame p95 | 9.100 | 9.100–9.100 | n/a |
| steady frame p99 | 9.220 | 9.220–9.220 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.015 | 0.015–0.015 | n/a |
| frame split RENDER | 0.836 | 0.836–0.836 | n/a |
| frame split GPU | 6.199 | 6.199–6.199 | n/a |
| frame split Pacing | 4.276 | 4.276–4.276 | n/a |
| frame split Remainder | -2.979 | -2.979–-2.979 | n/a |
| GPU frame commandBufferSpans | 6.199 | 6.199–6.199 | n/a |
| GPU frame envelope | 6.199 | 6.199–6.199 | n/a |
| GPU exclusive stage sum | 6.247 | 6.247–6.247 | n/a |
| GPU bakeSunShadowMap | 0.003 | 0.003–0.003 | n/a |
| GPU buildLightOcclusionGrid | 0.019 | 0.019–0.019 | n/a |
| GPU canvasClear | 0.156 | 0.156–0.156 | n/a |
| GPU computeLightVolume | 0.339 | 0.339–0.339 | n/a |
| GPU computeSunShadow | 0.012 | 0.012–0.012 | n/a |
| GPU computeVoxelAO | 0.015 | 0.015–0.015 | n/a |
| GPU computeVoxelAoPerAxis | 0.043 | 0.043–0.043 | n/a |
| GPU fbToScreen | 0.043 | 0.043–0.043 | n/a |
| GPU fogToTrixel | 0.013 | 0.013–0.013 | n/a |
| GPU guiToScreen | 0.145 | 0.145–0.145 | n/a |
| GPU lightingOverflow | 0.032 | 0.032–0.032 | n/a |
| GPU lightingToTrixel | 0.017 | 0.017–0.017 | n/a |
| GPU perAxisCellCompact | 0.086 | 0.086–0.086 | n/a |
| GPU perAxisSurfaceFb | 0.338 | 0.338–0.338 | n/a |
| GPU textToTrixel | 0.127 | 0.127–0.127 | n/a |
| GPU trixelToFb | 0.217 | 0.217–0.217 | n/a |
| GPU voxelCompact | 0.143 | 0.143–0.143 | n/a |
| GPU voxelPerAxisFinalize | 0.141 | 0.141–0.141 | n/a |
| GPU voxelPerAxisOverflow | 0.847 | 0.847–0.847 | n/a |
| GPU voxelPerAxisStore | 0.116 | 0.116–0.116 | n/a |
| GPU voxelSunFaces | 3.394 | 3.394–3.394 | n/a |
| input_to_present mean | 11.383 | 11.383–11.383 | n/a |
| input_to_present p99 | 16.271 | 16.271–16.271 | n/a |
| cursor_to_present mean | 7.157 | 7.157–7.157 | n/a |
| cursor_to_present p99 | 7.724 | 7.724–7.724 | n/a |
| frame_start_to_submit mean | 0.891 | 0.891–0.891 | n/a |
| frame_start_to_submit p99 | 1.104 | 1.104–1.104 | n/a |
| submit_to_present mean | 6.310 | 6.310–6.310 | n/a |
| submit_to_present p99 | 6.920 | 6.920–6.920 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 15 of each run excluded | 45 | 8.349 | 9.102 | 9.221 | 9.221 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.50 | 0.50–0.50 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 60 / 60 | 0 | 60 | 45.000 (0.000) | 5135 / 0 (60) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 45 / 45 | 1 | 0.00% (0-3) | 4=2 5=4 6=2 7=3 8=5 9=5 10=7 11=4 12=7 13=6 | 0.0003 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 40.044 | 40.044–40.044 | 42 | 2402.0 |
| bufferStagedBytes | 62875.733 | 62875.733–62875.733 | 2113440 | 3073488.0 |
| bufferStagedGpuCopies | 40.044 | 40.044–40.044 | 42 | 2402.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 28.000 | 28.000–28.000 | 28 | 1680.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 6.000 | 6.000–6.000 | 6 | 360.0 |
| draws | 11.000 | 11.000–11.000 | 11 | 660.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 734.9 | 734.9–734.9 |
