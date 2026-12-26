| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 9.430 | 9.430–9.430 | n/a |
| frame p95 | 10.730 | 10.730–10.730 | n/a |
| frame p99 | 11.070 | 11.070–11.070 | n/a |
| steady frame avg | 9.110 | 9.110–9.110 | n/a |
| steady frame p95 | 10.470 | 10.470–10.470 | n/a |
| steady frame p99 | 10.520 | 10.520–10.520 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.017 | 0.017–0.017 | n/a |
| frame split RENDER | 1.017 | 1.017–1.017 | n/a |
| frame split GPU | 8.727 | 8.727–8.727 | n/a |
| frame split Pacing | 0.830 | 0.830–0.830 | n/a |
| frame split Remainder | -1.158 | -1.158–-1.158 | n/a |
| GPU frame commandBufferSpans | 8.727 | 8.727–8.727 | n/a |
| GPU frame envelope | 8.727 | 8.727–8.727 | n/a |
| GPU exclusive stage sum | 8.987 | 8.987–8.987 | n/a |
| GPU bakeSunShadowMap | 0.102 | 0.102–0.102 | n/a |
| GPU buildLightOcclusionGrid | 0.017 | 0.017–0.017 | n/a |
| GPU canvasClear | 0.136 | 0.136–0.136 | n/a |
| GPU computeLightVolume | 0.254 | 0.254–0.254 | n/a |
| GPU computeSunShadow | 0.027 | 0.027–0.027 | n/a |
| GPU computeVoxelAO | 0.013 | 0.013–0.013 | n/a |
| GPU computeVoxelAoPerAxis | 0.037 | 0.037–0.037 | n/a |
| GPU fbToScreen | 0.028 | 0.028–0.028 | n/a |
| GPU fogToTrixel | 0.022 | 0.022–0.022 | n/a |
| GPU guiToScreen | 0.093 | 0.093–0.093 | n/a |
| GPU lightingOverflow | 0.040 | 0.040–0.040 | n/a |
| GPU lightingToTrixel | 0.014 | 0.014–0.014 | n/a |
| GPU perAxisCellCompact | 0.084 | 0.084–0.084 | n/a |
| GPU perAxisSurfaceFb | 1.958 | 1.958–1.958 | n/a |
| GPU textToTrixel | 0.115 | 0.115–0.115 | n/a |
| GPU trixelToFb | 0.197 | 0.197–0.197 | n/a |
| GPU voxelCompact | 0.216 | 0.216–0.216 | n/a |
| GPU voxelPerAxisFinalize | 0.574 | 0.574–0.574 | n/a |
| GPU voxelPerAxisOverflow | 2.271 | 2.271–2.271 | n/a |
| GPU voxelPerAxisStore | 0.297 | 0.297–0.297 | n/a |
| GPU voxelSunFaces | 2.492 | 2.492–2.492 | n/a |
| input_to_present mean | 14.331 | 14.331–14.331 | n/a |
| input_to_present p99 | 20.901 | 20.901–20.901 | n/a |
| cursor_to_present mean | 10.189 | 10.189–10.189 | n/a |
| cursor_to_present p99 | 12.326 | 12.326–12.326 | n/a |
| frame_start_to_submit mean | 1.539 | 1.539–1.539 | n/a |
| frame_start_to_submit p99 | 3.605 | 3.605–3.605 | n/a |
| submit_to_present mean | 8.709 | 8.709–8.709 | n/a |
| submit_to_present p99 | 9.598 | 9.598–9.598 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 15 of each run excluded | 45 | 9.112 | 10.466 | 10.520 | 10.520 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.60 | 0.60–0.60 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 60 / 60 | 0 | 60 | 45.000 (0.000) | 51719 / 0 (59) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 45 / 45 | 1 | 0.00% (0-3) | 9=6 10=9 11=17 12=3 13=10 | 0.0004 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 44.956 | 44.956–44.956 | 46 | 2668.0 |
| bufferStagedBytes | 1470065.244 | 1470065.244–1470065.244 | 2129116 | 66397736.0 |
| bufferStagedGpuCopies | 44.956 | 44.956–44.956 | 46 | 2668.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 32.000 | 32.000–32.000 | 35 | 1860.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 5.667 | 5.667–5.667 | 6 | 345.0 |
| draws | 11.000 | 11.000–11.000 | 11 | 660.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 741.4 | 741.4–741.4 |
