| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 8.370 | 8.370–8.370 | n/a |
| frame p95 | 8.720 | 8.720–8.720 | n/a |
| frame p99 | 9.260 | 9.260–9.260 | n/a |
| steady frame avg | 8.370 | 8.370–8.370 | n/a |
| steady frame p95 | 8.490 | 8.490–8.490 | n/a |
| steady frame p99 | 9.260 | 9.260–9.260 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.014 | 0.014–0.014 | n/a |
| frame split RENDER | 0.776 | 0.776–0.776 | n/a |
| frame split GPU | 7.144 | 7.144–7.144 | n/a |
| frame split Pacing | 4.174 | 4.174–4.174 | n/a |
| frame split Remainder | -3.740 | -3.740–-3.740 | n/a |
| GPU frame commandBufferSpans | 7.144 | 7.144–7.144 | n/a |
| GPU frame envelope | 7.144 | 7.144–7.144 | n/a |
| GPU exclusive stage sum | 7.389 | 7.389–7.389 | n/a |
| GPU bakeSunShadowMap | 0.002 | 0.002–0.002 | n/a |
| GPU buildLightOcclusionGrid | 0.014 | 0.014–0.014 | n/a |
| GPU canvasClear | 0.141 | 0.141–0.141 | n/a |
| GPU computeLightVolume | 0.251 | 0.251–0.251 | n/a |
| GPU computeSunShadow | 0.010 | 0.010–0.010 | n/a |
| GPU computeVoxelAO | 0.014 | 0.014–0.014 | n/a |
| GPU computeVoxelAoPerAxis | 0.036 | 0.036–0.036 | n/a |
| GPU fbToScreen | 0.028 | 0.028–0.028 | n/a |
| GPU fogToTrixel | 0.014 | 0.014–0.014 | n/a |
| GPU guiToScreen | 0.092 | 0.092–0.092 | n/a |
| GPU lightingOverflow | 0.030 | 0.030–0.030 | n/a |
| GPU lightingToTrixel | 0.015 | 0.015–0.015 | n/a |
| GPU perAxisCellCompact | 0.074 | 0.074–0.074 | n/a |
| GPU perAxisSurfaceFb | 0.580 | 0.580–0.580 | n/a |
| GPU textToTrixel | 0.118 | 0.118–0.118 | n/a |
| GPU trixelToFb | 0.196 | 0.196–0.196 | n/a |
| GPU voxelCompact | 0.193 | 0.193–0.193 | n/a |
| GPU voxelPerAxisFinalize | 0.526 | 0.526–0.526 | n/a |
| GPU voxelPerAxisOverflow | 2.327 | 2.327–2.327 | n/a |
| GPU voxelPerAxisStore | 0.306 | 0.306–0.306 | n/a |
| GPU voxelSunFaces | 2.419 | 2.419–2.419 | n/a |
| input_to_present mean | 12.315 | 12.315–12.315 | n/a |
| input_to_present p99 | 16.905 | 16.905–16.905 | n/a |
| cursor_to_present mean | 8.056 | 8.056–8.056 | n/a |
| cursor_to_present p99 | 8.625 | 8.625–8.625 | n/a |
| frame_start_to_submit mean | 0.816 | 0.816–0.816 | n/a |
| frame_start_to_submit p99 | 1.007 | 1.007–1.007 | n/a |
| submit_to_present mean | 7.277 | 7.277–7.277 | n/a |
| submit_to_present p99 | 7.832 | 7.832–7.832 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 15 of each run excluded | 45 | 8.366 | 8.494 | 9.261 | 9.261 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.50 | 0.50–0.50 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 60 / 60 | 0 | 60 | 45.000 (0.000) | 51719 / 0 (60) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 45 / 45 | 1 | 0.00% (0-3) | 9=32 11=8 12=1 13=4 | 0.0003 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 43.778 | 43.778–43.778 | 46 | 2615.0 |
| bufferStagedBytes | 579384.978 | 579384.978–579384.978 | 2129116 | 26317124.0 |
| bufferStagedGpuCopies | 43.778 | 43.778–43.778 | 46 | 2615.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 29.200 | 29.200–29.200 | 33 | 1734.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 6.000 | 6.000–6.000 | 6 | 360.0 |
| draws | 11.000 | 11.000–11.000 | 11 | 660.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 734.9 | 734.9–734.9 |
