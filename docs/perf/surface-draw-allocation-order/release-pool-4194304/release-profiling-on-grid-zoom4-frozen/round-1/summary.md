| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 27.650 | 27.650–27.650 | n/a |
| frame p95 | 31.480 | 31.480–31.480 | n/a |
| frame p99 | 35.900 | 35.900–35.900 | n/a |
| steady frame avg | 27.620 | 27.620–27.620 | n/a |
| steady frame p95 | 31.480 | 31.480–31.480 | n/a |
| steady frame p99 | 35.900 | 35.900–35.900 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.038 | 0.038–0.038 | n/a |
| frame split RENDER | 1.008 | 1.008–1.008 | n/a |
| frame split GPU | 27.013 | 27.013–27.013 | n/a |
| frame split Pacing | 0.137 | 0.137–0.137 | n/a |
| frame split Remainder | -0.542 | -0.542–-0.542 | n/a |
| GPU frame commandBufferSpans | 27.013 | 27.013–27.013 | n/a |
| GPU frame envelope | 27.013 | 27.013–27.013 | n/a |
| GPU exclusive stage sum | 28.872 | 28.872–28.872 | n/a |
| GPU bakeSunShadowMap | 1.860 | 1.860–1.860 | n/a |
| GPU buildLightOcclusionGrid | 0.020 | 0.020–0.020 | n/a |
| GPU canvasClear | 0.136 | 0.136–0.136 | n/a |
| GPU computeLightVolume | 0.351 | 0.351–0.351 | n/a |
| GPU computeSunShadow | 0.034 | 0.034–0.034 | n/a |
| GPU computeVoxelAO | 0.014 | 0.014–0.014 | n/a |
| GPU computeVoxelAoPerAxis | 0.388 | 0.388–0.388 | n/a |
| GPU fbToScreen | 0.029 | 0.029–0.029 | n/a |
| GPU fogToTrixel | 0.014 | 0.014–0.014 | n/a |
| GPU guiToScreen | 0.093 | 0.093–0.093 | n/a |
| GPU lightingOverflow | 0.034 | 0.034–0.034 | n/a |
| GPU lightingToTrixel | 0.021 | 0.021–0.021 | n/a |
| GPU perAxisCellCompact | 0.085 | 0.085–0.085 | n/a |
| GPU perAxisSurfaceFb | 16.861 | 16.861–16.861 | n/a |
| GPU textToTrixel | 0.132 | 0.132–0.132 | n/a |
| GPU trixelToFb | 2.037 | 2.037–2.037 | n/a |
| GPU voxelCompact | 0.182 | 0.182–0.182 | n/a |
| GPU voxelPerAxisFinalize | 0.570 | 0.570–0.570 | n/a |
| GPU voxelPerAxisOverflow | 2.299 | 2.299–2.299 | n/a |
| GPU voxelPerAxisStore | 0.318 | 0.318–0.318 | n/a |
| GPU voxelSunFaces | 3.395 | 3.395–3.395 | n/a |
| input_to_present mean | 29.954 | 29.954–29.954 | n/a |
| input_to_present p99 | 41.701 | 41.701–41.701 | n/a |
| cursor_to_present mean | 29.927 | 29.927–29.927 | n/a |
| cursor_to_present p99 | 41.687 | 41.687–41.687 | n/a |
| frame_start_to_submit mean | 3.230 | 3.230–3.230 | n/a |
| frame_start_to_submit p99 | 14.689 | 14.689–14.689 | n/a |
| submit_to_present mean | 27.353 | 27.353–27.353 | n/a |
| submit_to_present p99 | 35.746 | 35.746–35.746 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 15 of each run excluded | 45 | 27.622 | 31.484 | 35.904 | 35.904 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.70 | 1.70–1.70 | 2 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 60 / 60 | 0 | 60 | 45.000 (0.000) | 51719 / 0 (59) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 45 / 45 | 1 | 0.00% (0-3) | 4=10 5=11 6=11 7=4 8=8 13=1 | 0.0004 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 44.444 | 44.444–44.444 | 46 | 2645.0 |
| bufferStagedBytes | 1048895.200 | 1048895.200–1048895.200 | 2129116 | 47445084.0 |
| bufferStagedGpuCopies | 44.444 | 44.444–44.444 | 46 | 2645.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 31.244 | 31.244–31.244 | 35 | 1826.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 5.711 | 5.711–5.711 | 6 | 347.0 |
| draws | 11.000 | 11.000–11.000 | 11 | 660.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 942.9 | 942.9–942.9 |
