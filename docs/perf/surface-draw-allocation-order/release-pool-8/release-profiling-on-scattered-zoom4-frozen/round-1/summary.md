| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 9.380 | 9.380–9.380 | n/a |
| frame p95 | 10.850 | 10.850–10.850 | n/a |
| frame p99 | 11.050 | 11.050–11.050 | n/a |
| steady frame avg | 8.970 | 8.970–8.970 | n/a |
| steady frame p95 | 10.690 | 10.690–10.690 | n/a |
| steady frame p99 | 10.850 | 10.850–10.850 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.017 | 0.017–0.017 | n/a |
| frame split RENDER | 2.071 | 2.071–2.071 | n/a |
| frame split GPU | 7.715 | 7.715–7.715 | n/a |
| frame split Pacing | 2.999 | 2.999–2.999 | n/a |
| frame split Remainder | -3.426 | -3.426–-3.426 | n/a |
| GPU frame commandBufferSpans | 7.715 | 7.715–7.715 | n/a |
| GPU frame envelope | 7.715 | 7.715–7.715 | n/a |
| GPU exclusive stage sum | 7.995 | 7.995–7.995 | n/a |
| GPU bakeSunShadowMap | 0.056 | 0.056–0.056 | n/a |
| GPU buildLightOcclusionGrid | 0.016 | 0.016–0.016 | n/a |
| GPU canvasClear | 0.140 | 0.140–0.140 | n/a |
| GPU computeLightVolume | 0.252 | 0.252–0.252 | n/a |
| GPU computeSunShadow | 0.027 | 0.027–0.027 | n/a |
| GPU computeVoxelAO | 0.013 | 0.013–0.013 | n/a |
| GPU computeVoxelAoPerAxis | 0.031 | 0.031–0.031 | n/a |
| GPU fbToScreen | 0.029 | 0.029–0.029 | n/a |
| GPU fogToTrixel | 0.016 | 0.016–0.016 | n/a |
| GPU guiToScreen | 0.092 | 0.092–0.092 | n/a |
| GPU lightingOverflow | 0.034 | 0.034–0.034 | n/a |
| GPU lightingToTrixel | 0.015 | 0.015–0.015 | n/a |
| GPU perAxisCellCompact | 0.079 | 0.079–0.079 | n/a |
| GPU perAxisSurfaceFb | 0.576 | 0.576–0.576 | n/a |
| GPU textToTrixel | 0.111 | 0.111–0.111 | n/a |
| GPU trixelToFb | 0.276 | 0.276–0.276 | n/a |
| GPU voxelCompact | 0.248 | 0.248–0.248 | n/a |
| GPU voxelPerAxisFinalize | 0.682 | 0.682–0.682 | n/a |
| GPU voxelPerAxisOverflow | 2.308 | 2.308–2.308 | n/a |
| GPU voxelPerAxisStore | 0.356 | 0.356–0.356 | n/a |
| GPU voxelSunFaces | 2.636 | 2.636–2.636 | n/a |
| input_to_present mean | 14.195 | 14.195–14.195 | n/a |
| input_to_present p99 | 21.180 | 21.180–21.180 | n/a |
| cursor_to_present mean | 9.986 | 9.986–9.986 | n/a |
| cursor_to_present p99 | 10.659 | 10.659–10.659 | n/a |
| frame_start_to_submit mean | 2.182 | 2.182–2.182 | n/a |
| frame_start_to_submit p99 | 2.536 | 2.536–2.536 | n/a |
| submit_to_present mean | 7.857 | 7.857–7.857 | n/a |
| submit_to_present p99 | 8.590 | 8.590–8.590 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 15 of each run excluded | 45 | 8.970 | 10.689 | 10.846 | 10.846 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.60 | 0.60–0.60 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 60 / 60 | 0 | 60 | 45.000 (0.000) | 51719 / 0 (59) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 45 / 45 | 1 | 0.00% (0-3) | 4=3 5=10 6=15 7=7 8=10 | 0.0004 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 44.400 | 44.400–44.400 | 46 | 2643.0 |
| bufferStagedBytes | 1094109.778 | 1094109.778–1094109.778 | 2129116 | 49479740.0 |
| bufferStagedGpuCopies | 44.400 | 44.400–44.400 | 46 | 2643.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 30.222 | 30.222–30.222 | 35 | 1780.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 5.956 | 5.956–5.956 | 6 | 358.0 |
| draws | 11.000 | 11.000–11.000 | 11 | 660.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 734.9 | 734.9–734.9 |
