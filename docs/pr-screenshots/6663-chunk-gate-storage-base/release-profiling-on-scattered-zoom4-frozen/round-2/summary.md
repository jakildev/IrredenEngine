| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 8.590 | 8.590–8.590 | n/a |
| frame p95 | 9.280 | 9.280–9.280 | n/a |
| frame p99 | 9.470 | 9.470–9.470 | n/a |
| steady frame avg | 8.460 | 8.460–8.460 | n/a |
| steady frame p95 | 8.870 | 8.870–8.870 | n/a |
| steady frame p99 | 9.280 | 9.280–9.280 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.014 | 0.014–0.014 | n/a |
| frame split RENDER | 0.808 | 0.808–0.808 | n/a |
| frame split GPU | 7.600 | 7.600–7.600 | n/a |
| frame split Pacing | 4.239 | 4.239–4.239 | n/a |
| frame split Remainder | -4.075 | -4.075–-4.075 | n/a |
| GPU frame commandBufferSpans | 7.600 | 7.600–7.600 | n/a |
| GPU frame envelope | 7.600 | 7.600–7.600 | n/a |
| GPU exclusive stage sum | 7.956 | 7.956–7.956 | n/a |
| GPU bakeSunShadowMap | 0.003 | 0.003–0.003 | n/a |
| GPU buildLightOcclusionGrid | 0.015 | 0.015–0.015 | n/a |
| GPU canvasClear | 0.147 | 0.147–0.147 | n/a |
| GPU computeLightVolume | 0.249 | 0.249–0.249 | n/a |
| GPU computeSunShadow | 0.012 | 0.012–0.012 | n/a |
| GPU computeVoxelAO | 0.015 | 0.015–0.015 | n/a |
| GPU computeVoxelAoPerAxis | 0.037 | 0.037–0.037 | n/a |
| GPU fbToScreen | 0.029 | 0.029–0.029 | n/a |
| GPU fogToTrixel | 0.016 | 0.016–0.016 | n/a |
| GPU guiToScreen | 0.096 | 0.096–0.096 | n/a |
| GPU lightingOverflow | 0.031 | 0.031–0.031 | n/a |
| GPU lightingToTrixel | 0.017 | 0.017–0.017 | n/a |
| GPU perAxisCellCompact | 0.074 | 0.074–0.074 | n/a |
| GPU perAxisSurfaceFb | 0.576 | 0.576–0.576 | n/a |
| GPU textToTrixel | 0.118 | 0.118–0.118 | n/a |
| GPU trixelToFb | 0.296 | 0.296–0.296 | n/a |
| GPU voxelCompact | 0.226 | 0.226–0.226 | n/a |
| GPU voxelPerAxisFinalize | 0.658 | 0.658–0.658 | n/a |
| GPU voxelPerAxisOverflow | 2.348 | 2.348–2.348 | n/a |
| GPU voxelPerAxisStore | 0.358 | 0.358–0.358 | n/a |
| GPU voxelSunFaces | 2.634 | 2.634–2.634 | n/a |
| input_to_present mean | 12.541 | 12.541–12.541 | n/a |
| input_to_present p99 | 17.627 | 17.627–17.627 | n/a |
| cursor_to_present mean | 8.414 | 8.414–8.414 | n/a |
| cursor_to_present p99 | 9.383 | 9.383–9.383 | n/a |
| frame_start_to_submit mean | 0.847 | 0.847–0.847 | n/a |
| frame_start_to_submit p99 | 1.224 | 1.224–1.224 | n/a |
| submit_to_present mean | 7.607 | 7.607–7.607 | n/a |
| submit_to_present p99 | 8.680 | 8.680–8.680 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 15 of each run excluded | 45 | 8.458 | 8.865 | 9.276 | 9.276 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.50 | 0.50–0.50 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 60 / 60 | 0 | 60 | 45.000 (0.000) | 51719 / 0 (60) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 45 / 45 | 1 | 0.00% (0-3) | 4=13 5=9 6=10 7=6 8=7 | 0.0004 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 44.067 | 44.067–44.067 | 46 | 2628.0 |
| bufferStagedBytes | 767536.356 | 767536.356–767536.356 | 2129116 | 34783936.0 |
| bufferStagedGpuCopies | 44.067 | 44.067–44.067 | 46 | 2628.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 29.867 | 29.867–29.867 | 35 | 1764.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 5.956 | 5.956–5.956 | 6 | 358.0 |
| draws | 11.000 | 11.000–11.000 | 11 | 660.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 734.9 | 734.9–734.9 |
