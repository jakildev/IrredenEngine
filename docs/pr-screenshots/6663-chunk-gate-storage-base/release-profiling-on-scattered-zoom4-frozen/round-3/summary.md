| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 8.520 | 8.520–8.520 | n/a |
| frame p95 | 8.960 | 8.960–8.960 | n/a |
| frame p99 | 9.280 | 9.280–9.280 | n/a |
| steady frame avg | 8.440 | 8.440–8.440 | n/a |
| steady frame p95 | 8.710 | 8.710–8.710 | n/a |
| steady frame p99 | 9.280 | 9.280–9.280 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.014 | 0.014–0.014 | n/a |
| frame split RENDER | 0.812 | 0.812–0.812 | n/a |
| frame split GPU | 7.505 | 7.505–7.505 | n/a |
| frame split Pacing | 4.089 | 4.089–4.089 | n/a |
| frame split Remainder | -3.904 | -3.904–-3.904 | n/a |
| GPU frame commandBufferSpans | 7.505 | 7.505–7.505 | n/a |
| GPU frame envelope | 7.505 | 7.505–7.505 | n/a |
| GPU exclusive stage sum | 7.726 | 7.726–7.726 | n/a |
| GPU bakeSunShadowMap | 0.002 | 0.002–0.002 | n/a |
| GPU buildLightOcclusionGrid | 0.015 | 0.015–0.015 | n/a |
| GPU canvasClear | 0.141 | 0.141–0.141 | n/a |
| GPU computeLightVolume | 0.248 | 0.248–0.248 | n/a |
| GPU computeSunShadow | 0.011 | 0.011–0.011 | n/a |
| GPU computeVoxelAO | 0.014 | 0.014–0.014 | n/a |
| GPU computeVoxelAoPerAxis | 0.035 | 0.035–0.035 | n/a |
| GPU fbToScreen | 0.028 | 0.028–0.028 | n/a |
| GPU fogToTrixel | 0.015 | 0.015–0.015 | n/a |
| GPU guiToScreen | 0.092 | 0.092–0.092 | n/a |
| GPU lightingOverflow | 0.033 | 0.033–0.033 | n/a |
| GPU lightingToTrixel | 0.016 | 0.016–0.016 | n/a |
| GPU perAxisCellCompact | 0.072 | 0.072–0.072 | n/a |
| GPU perAxisSurfaceFb | 0.571 | 0.571–0.571 | n/a |
| GPU textToTrixel | 0.116 | 0.116–0.116 | n/a |
| GPU trixelToFb | 0.195 | 0.195–0.195 | n/a |
| GPU voxelCompact | 0.217 | 0.217–0.217 | n/a |
| GPU voxelPerAxisFinalize | 0.656 | 0.656–0.656 | n/a |
| GPU voxelPerAxisOverflow | 2.294 | 2.294–2.294 | n/a |
| GPU voxelPerAxisStore | 0.343 | 0.343–0.343 | n/a |
| GPU voxelSunFaces | 2.611 | 2.611–2.611 | n/a |
| input_to_present mean | 12.675 | 12.675–12.675 | n/a |
| input_to_present p99 | 17.377 | 17.377–17.377 | n/a |
| cursor_to_present mean | 8.389 | 8.389–8.389 | n/a |
| cursor_to_present p99 | 9.153 | 9.153–9.153 | n/a |
| frame_start_to_submit mean | 0.880 | 0.880–0.880 | n/a |
| frame_start_to_submit p99 | 1.380 | 1.380–1.380 | n/a |
| submit_to_present mean | 7.548 | 7.548–7.548 | n/a |
| submit_to_present p99 | 8.286 | 8.286–8.286 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 15 of each run excluded | 45 | 8.440 | 8.709 | 9.282 | 9.282 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.50 | 0.50–0.50 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 60 / 60 | 0 | 60 | 45.000 (0.000) | 51719 / 0 (59) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 45 / 45 | 1 | 0.00% (0-3) | 4=6 5=4 6=10 9=7 10=10 11=2 12=4 13=2 | 0.0004 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 44.067 | 44.067–44.067 | 46 | 2628.0 |
| bufferStagedBytes | 767536.356 | 767536.356–767536.356 | 2129116 | 34783936.0 |
| bufferStagedGpuCopies | 44.067 | 44.067–44.067 | 46 | 2628.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 29.956 | 29.956–29.956 | 35 | 1768.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 5.933 | 5.933–5.933 | 6 | 357.0 |
| draws | 11.000 | 11.000–11.000 | 11 | 660.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 734.9 | 734.9–734.9 |
