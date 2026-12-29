| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 8.560 | 8.560–8.560 | n/a |
| frame p95 | 9.190 | 9.190–9.190 | n/a |
| frame p99 | 9.300 | 9.300–9.300 | n/a |
| steady frame avg | 8.470 | 8.470–8.470 | n/a |
| steady frame p95 | 9.090 | 9.090–9.090 | n/a |
| steady frame p99 | 9.280 | 9.280–9.280 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.015 | 0.015–0.015 | n/a |
| frame split RENDER | 0.803 | 0.803–0.803 | n/a |
| frame split GPU | 7.493 | 7.493–7.493 | n/a |
| frame split Pacing | 4.194 | 4.194–4.194 | n/a |
| frame split Remainder | -3.946 | -3.946–-3.946 | n/a |
| GPU frame commandBufferSpans | 7.493 | 7.493–7.493 | n/a |
| GPU frame envelope | 7.493 | 7.493–7.493 | n/a |
| GPU exclusive stage sum | 7.762 | 7.762–7.762 | n/a |
| GPU bakeSunShadowMap | 0.002 | 0.002–0.002 | n/a |
| GPU buildLightOcclusionGrid | 0.017 | 0.017–0.017 | n/a |
| GPU canvasClear | 0.141 | 0.141–0.141 | n/a |
| GPU computeLightVolume | 0.253 | 0.253–0.253 | n/a |
| GPU computeSunShadow | 0.012 | 0.012–0.012 | n/a |
| GPU computeVoxelAO | 0.017 | 0.017–0.017 | n/a |
| GPU computeVoxelAoPerAxis | 0.035 | 0.035–0.035 | n/a |
| GPU fbToScreen | 0.028 | 0.028–0.028 | n/a |
| GPU fogToTrixel | 0.015 | 0.015–0.015 | n/a |
| GPU guiToScreen | 0.093 | 0.093–0.093 | n/a |
| GPU lightingOverflow | 0.032 | 0.032–0.032 | n/a |
| GPU lightingToTrixel | 0.015 | 0.015–0.015 | n/a |
| GPU perAxisCellCompact | 0.073 | 0.073–0.073 | n/a |
| GPU perAxisSurfaceFb | 0.578 | 0.578–0.578 | n/a |
| GPU textToTrixel | 0.118 | 0.118–0.118 | n/a |
| GPU trixelToFb | 0.132 | 0.132–0.132 | n/a |
| GPU voxelCompact | 0.232 | 0.232–0.232 | n/a |
| GPU voxelPerAxisFinalize | 0.657 | 0.657–0.657 | n/a |
| GPU voxelPerAxisOverflow | 2.348 | 2.348–2.348 | n/a |
| GPU voxelPerAxisStore | 0.335 | 0.335–0.335 | n/a |
| GPU voxelSunFaces | 2.629 | 2.629–2.629 | n/a |
| input_to_present mean | 12.582 | 12.582–12.582 | n/a |
| input_to_present p99 | 18.520 | 18.520–18.520 | n/a |
| cursor_to_present mean | 8.426 | 8.426–8.426 | n/a |
| cursor_to_present p99 | 9.331 | 9.331–9.331 | n/a |
| frame_start_to_submit mean | 0.909 | 0.909–0.909 | n/a |
| frame_start_to_submit p99 | 1.759 | 1.759–1.759 | n/a |
| submit_to_present mean | 7.559 | 7.559–7.559 | n/a |
| submit_to_present p99 | 8.467 | 8.467–8.467 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 15 of each run excluded | 45 | 8.467 | 9.086 | 9.280 | 9.280 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.50 | 0.50–0.50 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 60 / 60 | 0 | 60 | 45.000 (0.000) | 51719 / 0 (59) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 45 / 45 | 1 | 0.00% (0-3) | 4=7 5=22 6=7 7=6 8=3 | 0.0003 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 44.200 | 44.200–44.200 | 46 | 2634.0 |
| bufferStagedBytes | 907347.556 | 907347.556–907347.556 | 2129116 | 41075440.0 |
| bufferStagedGpuCopies | 44.200 | 44.200–44.200 | 46 | 2634.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 30.333 | 30.333–30.333 | 35 | 1785.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 5.778 | 5.778–5.778 | 6 | 350.0 |
| draws | 11.000 | 11.000–11.000 | 11 | 660.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 734.9 | 734.9–734.9 |
