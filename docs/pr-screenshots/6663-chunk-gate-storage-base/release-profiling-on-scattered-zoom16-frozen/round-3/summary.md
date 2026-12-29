| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 8.510 | 8.510–8.510 | n/a |
| frame p95 | 9.740 | 9.740–9.740 | n/a |
| frame p99 | 10.100 | 10.100–10.100 | n/a |
| steady frame avg | 8.570 | 8.570–8.570 | n/a |
| steady frame p95 | 9.740 | 9.740–9.740 | n/a |
| steady frame p99 | 10.100 | 10.100–10.100 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.026 | 0.026–0.026 | n/a |
| frame split RENDER | 1.826 | 1.826–1.826 | n/a |
| frame split GPU | 6.387 | 6.387–6.387 | n/a |
| frame split Pacing | 3.049 | 3.049–3.049 | n/a |
| frame split Remainder | -2.775 | -2.775–-2.775 | n/a |
| GPU frame commandBufferSpans | 6.387 | 6.387–6.387 | n/a |
| GPU frame envelope | 6.387 | 6.387–6.387 | n/a |
| GPU exclusive stage sum | 6.385 | 6.385–6.385 | n/a |
| GPU bakeSunShadowMap | 0.002 | 0.002–0.002 | n/a |
| GPU buildLightOcclusionGrid | 0.016 | 0.016–0.016 | n/a |
| GPU canvasClear | 0.137 | 0.137–0.137 | n/a |
| GPU computeLightVolume | 0.277 | 0.277–0.277 | n/a |
| GPU computeSunShadow | 0.012 | 0.012–0.012 | n/a |
| GPU computeVoxelAO | 0.015 | 0.015–0.015 | n/a |
| GPU computeVoxelAoPerAxis | 0.039 | 0.039–0.039 | n/a |
| GPU fbToScreen | 0.035 | 0.035–0.035 | n/a |
| GPU fogToTrixel | 0.014 | 0.014–0.014 | n/a |
| GPU guiToScreen | 0.116 | 0.116–0.116 | n/a |
| GPU lightingOverflow | 0.024 | 0.024–0.024 | n/a |
| GPU lightingToTrixel | 0.016 | 0.016–0.016 | n/a |
| GPU perAxisCellCompact | 0.080 | 0.080–0.080 | n/a |
| GPU perAxisSurfaceFb | 0.267 | 0.267–0.267 | n/a |
| GPU textToTrixel | 0.095 | 0.095–0.095 | n/a |
| GPU trixelToFb | 0.172 | 0.172–0.172 | n/a |
| GPU voxelCompact | 0.232 | 0.232–0.232 | n/a |
| GPU voxelPerAxisFinalize | 0.206 | 0.206–0.206 | n/a |
| GPU voxelPerAxisOverflow | 0.762 | 0.762–0.762 | n/a |
| GPU voxelPerAxisStore | 0.148 | 0.148–0.148 | n/a |
| GPU voxelSunFaces | 3.722 | 3.722–3.722 | n/a |
| input_to_present mean | 13.233 | 13.233–13.233 | n/a |
| input_to_present p99 | 23.879 | 23.879–23.879 | n/a |
| cursor_to_present mean | 8.886 | 8.886–8.886 | n/a |
| cursor_to_present p99 | 11.024 | 11.024–11.024 | n/a |
| frame_start_to_submit mean | 2.255 | 2.255–2.255 | n/a |
| frame_start_to_submit p99 | 4.182 | 4.182–4.182 | n/a |
| submit_to_present mean | 6.710 | 6.710–6.710 | n/a |
| submit_to_present p99 | 7.342 | 7.342–7.342 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 15 of each run excluded | 45 | 8.571 | 9.741 | 10.101 | 10.101 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.50 | 0.50–0.50 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 60 / 60 | 0 | 60 | 45.000 (0.000) | 5135 / 0 (60) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 45 / 45 | 1 | 68.89% (0-3) | 0=9 1=5 2=13 3=4 9=5 10=1 11=1 12=2 13=5 | 0.0004 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 44.267 | 44.267–44.267 | 46 | 2637.0 |
| bufferStagedBytes | 954298.578 | 954298.578–954298.578 | 2129116 | 43188236.0 |
| bufferStagedGpuCopies | 44.267 | 44.267–44.267 | 46 | 2637.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 29.911 | 29.911–29.911 | 33 | 1766.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 6.000 | 6.000–6.000 | 6 | 360.0 |
| draws | 11.000 | 11.000–11.000 | 11 | 660.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 734.9 | 734.9–734.9 |
