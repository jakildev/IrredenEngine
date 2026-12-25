| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 9.180 | 9.180–9.180 | n/a |
| frame p95 | 9.760 | 9.760–9.760 | n/a |
| frame p99 | 10.440 | 10.440–10.440 | n/a |
| steady frame avg | 9.210 | 9.210–9.210 | n/a |
| steady frame p95 | 9.760 | 9.760–9.760 | n/a |
| steady frame p99 | 10.090 | 10.090–10.090 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.016 | 0.016–0.016 | n/a |
| frame split RENDER | 0.994 | 0.994–0.994 | n/a |
| frame split GPU | 8.527 | 8.527–8.527 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -0.356 | -0.356–-0.356 | n/a |
| GPU frame commandBufferSpans | 8.527 | 8.527–8.527 | n/a |
| GPU frame envelope | 8.527 | 8.527–8.527 | n/a |
| GPU exclusive stage sum | 9.469 | 9.469–9.469 | n/a |
| GPU bakeSunShadowMap | 0.109 | 0.109–0.109 | n/a |
| GPU buildLightOcclusionGrid | 0.020 | 0.020–0.020 | n/a |
| GPU canvasClear | 0.133 | 0.133–0.133 | n/a |
| GPU computeLightVolume | 0.258 | 0.258–0.258 | n/a |
| GPU computeSunShadow | 0.029 | 0.029–0.029 | n/a |
| GPU computeVoxelAO | 0.014 | 0.014–0.014 | n/a |
| GPU computeVoxelAoPerAxis | 0.039 | 0.039–0.039 | n/a |
| GPU fbToScreen | 0.041 | 0.041–0.041 | n/a |
| GPU fogToTrixel | 0.016 | 0.016–0.016 | n/a |
| GPU guiToScreen | 0.111 | 0.111–0.111 | n/a |
| GPU lightingOverflow | 0.035 | 0.035–0.035 | n/a |
| GPU lightingToTrixel | 0.013 | 0.013–0.013 | n/a |
| GPU perAxisCellCompact | 0.098 | 0.098–0.098 | n/a |
| GPU perAxisSurfaceFb | 2.013 | 2.013–2.013 | n/a |
| GPU textToTrixel | 0.118 | 0.118–0.118 | n/a |
| GPU trixelToFb | 0.511 | 0.511–0.511 | n/a |
| GPU voxelCompact | 0.216 | 0.216–0.216 | n/a |
| GPU voxelPerAxisFinalize | 0.564 | 0.564–0.564 | n/a |
| GPU voxelPerAxisOverflow | 2.317 | 2.317–2.317 | n/a |
| GPU voxelPerAxisStore | 0.302 | 0.302–0.302 | n/a |
| GPU voxelSunFaces | 2.514 | 2.514–2.514 | n/a |
| input_to_present mean | 13.869 | 13.869–13.869 | n/a |
| input_to_present p99 | 20.181 | 20.181–20.181 | n/a |
| cursor_to_present mean | 9.780 | 9.780–9.780 | n/a |
| cursor_to_present p99 | 11.362 | 11.362–11.362 | n/a |
| frame_start_to_submit mean | 1.220 | 1.220–1.220 | n/a |
| frame_start_to_submit p99 | 2.191 | 2.191–2.191 | n/a |
| submit_to_present mean | 8.612 | 8.612–8.612 | n/a |
| submit_to_present p99 | 10.019 | 10.019–10.019 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 9.206 | 9.763 | 10.089 | 10.915 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.60 | 0.60–0.60 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 45.000 (0.000) | 51719 / 0 (300) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 4=39 5=48 6=47 7=43 8=45 10=3 | 0.0002 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 44.898 | 44.898–44.898 | 46 | 13467.0 |
| bufferStagedBytes | 1395707.644 | 1395707.644–1395707.644 | 2129116 | 418675828.0 |
| bufferStagedGpuCopies | 44.898 | 44.898–44.898 | 46 | 13467.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 31.782 | 31.782–31.782 | 35 | 9526.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 5.676 | 5.676–5.676 | 6 | 1701.0 |
| draws | 11.000 | 11.000–11.000 | 11 | 3300.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 741.4 | 741.4–741.4 |
