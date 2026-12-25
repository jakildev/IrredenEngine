| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 53.400 | 53.400–53.400 | n/a |
| frame p95 | 84.900 | 84.900–84.900 | n/a |
| frame p99 | 357.910 | 357.910–357.910 | n/a |
| steady frame avg | 45.330 | 45.330–45.330 | n/a |
| steady frame p95 | 55.330 | 55.330–55.330 | n/a |
| steady frame p99 | 59.340 | 59.340–59.340 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 30.544 | 30.544–30.544 | n/a |
| frame split RENDER | 9.215 | 9.215–9.215 | n/a |
| frame split GPU | 8.822 | 8.822–8.822 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 4.821 | 4.821–4.821 | n/a |
| GPU frame commandBufferSpans | 8.822 | 8.822–8.822 | n/a |
| GPU frame envelope | 8.822 | 8.822–8.822 | n/a |
| GPU exclusive stage sum | 8.960 | 8.960–8.960 | n/a |
| GPU bakeSunShadowMap | 0.086 | 0.086–0.086 | n/a |
| GPU canvasClear | 0.184 | 0.184–0.184 | n/a |
| GPU computeLightVolume | 0.374 | 0.374–0.374 | n/a |
| GPU computeSunShadow | 0.039 | 0.039–0.039 | n/a |
| GPU computeVoxelAO | 0.016 | 0.016–0.016 | n/a |
| GPU computeVoxelAoPerAxis | 0.042 | 0.042–0.042 | n/a |
| GPU fbToScreen | 0.047 | 0.047–0.047 | n/a |
| GPU fogToTrixel | 0.014 | 0.014–0.014 | n/a |
| GPU guiToScreen | 0.156 | 0.156–0.156 | n/a |
| GPU lightingOverflow | 0.045 | 0.045–0.045 | n/a |
| GPU lightingToTrixel | 0.018 | 0.018–0.018 | n/a |
| GPU perAxisCellCompact | 0.088 | 0.088–0.088 | n/a |
| GPU perAxisSurfaceFb | 0.369 | 0.369–0.369 | n/a |
| GPU textToTrixel | 0.119 | 0.119–0.119 | n/a |
| GPU trixelToFb | 0.302 | 0.302–0.302 | n/a |
| GPU voxelCompact | 0.288 | 0.288–0.288 | n/a |
| GPU voxelPerAxisFinalize | 0.251 | 0.251–0.251 | n/a |
| GPU voxelPerAxisOverflow | 0.920 | 0.920–0.920 | n/a |
| GPU voxelPerAxisStore | 0.308 | 0.308–0.308 | n/a |
| GPU voxelSunFaces | 5.294 | 5.294–5.294 | n/a |
| input_to_present mean | 26.934 | 26.934–26.934 | n/a |
| input_to_present p99 | 32.841 | 32.841–32.841 | n/a |
| cursor_to_present mean | 17.078 | 17.078–17.078 | n/a |
| cursor_to_present p99 | 22.290 | 22.290–22.290 | n/a |
| frame_start_to_submit mean | 36.278 | 36.278–36.278 | n/a |
| frame_start_to_submit p99 | 50.854 | 50.854–50.854 | n/a |
| submit_to_present mean | 8.928 | 8.928–8.928 | n/a |
| submit_to_present p99 | 13.711 | 13.711–13.711 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 15 of each run excluded | 45 | 45.332 | 55.326 | 59.340 | 59.340 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 3.00 | 3.00–3.00 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 60 / 60 | 0 | 60 | 45.000 (0.000) | 13168 / 0 (59) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 45 / 45 | 0 | 0.00% (0-3) | 9=10 10=9 11=11 12=9 13=6 | 0.0004 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 3 | 5.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 41943040 | 62914560.0 |
| bufferStagedPatches | 44.000 | 44.000–44.000 | 47 | 2643.0 |
| bufferStagedBytes | 16016320.000 | 16016320.000–16016320.000 | 36141320 | 981104200.0 |
| bufferStagedGpuCopies | 44.000 | 44.000–44.000 | 47 | 2643.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 28.000 | 28.000–28.000 | 28 | 1679.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 6.000 | 6.000–6.000 | 6 | 360.0 |
| draws | 11.000 | 11.000–11.000 | 11 | 660.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 760.4 | 760.4–760.4 |
