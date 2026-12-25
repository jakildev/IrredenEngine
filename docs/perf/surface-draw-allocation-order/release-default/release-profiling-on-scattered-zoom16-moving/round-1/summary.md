| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 36.280 | 36.280–36.280 | n/a |
| frame p95 | 57.380 | 57.380–57.380 | n/a |
| frame p99 | 378.460 | 378.460–378.460 | n/a |
| steady frame avg | 27.080 | 27.080–27.080 | n/a |
| steady frame p95 | 36.290 | 36.290–36.290 | n/a |
| steady frame p99 | 37.820 | 37.820–37.820 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 14.402 | 14.402–14.402 | n/a |
| frame split RENDER | 7.952 | 7.952–7.952 | n/a |
| frame split GPU | 9.413 | 9.413–9.413 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 4.508 | 4.508–4.508 | n/a |
| GPU frame commandBufferSpans | 9.413 | 9.413–9.413 | n/a |
| GPU frame envelope | 9.413 | 9.413–9.413 | n/a |
| GPU exclusive stage sum | 8.484 | 8.484–8.484 | n/a |
| GPU bakeSunShadowMap | 0.144 | 0.144–0.144 | n/a |
| GPU buildLightOcclusionGrid | 0.017 | 0.017–0.017 | n/a |
| GPU canvasClear | 0.178 | 0.178–0.178 | n/a |
| GPU computeLightVolume | 0.357 | 0.357–0.357 | n/a |
| GPU computeSunShadow | 0.038 | 0.038–0.038 | n/a |
| GPU computeVoxelAO | 0.015 | 0.015–0.015 | n/a |
| GPU computeVoxelAoPerAxis | 0.048 | 0.048–0.048 | n/a |
| GPU fbToScreen | 0.044 | 0.044–0.044 | n/a |
| GPU fogToTrixel | 0.014 | 0.014–0.014 | n/a |
| GPU guiToScreen | 0.154 | 0.154–0.154 | n/a |
| GPU lightingOverflow | 0.042 | 0.042–0.042 | n/a |
| GPU lightingToTrixel | 0.017 | 0.017–0.017 | n/a |
| GPU perAxisCellCompact | 0.089 | 0.089–0.089 | n/a |
| GPU perAxisSurfaceFb | 0.346 | 0.346–0.346 | n/a |
| GPU textToTrixel | 0.118 | 0.118–0.118 | n/a |
| GPU trixelToFb | 0.329 | 0.329–0.329 | n/a |
| GPU voxelCompact | 0.277 | 0.277–0.277 | n/a |
| GPU voxelPerAxisFinalize | 0.239 | 0.239–0.239 | n/a |
| GPU voxelPerAxisOverflow | 0.866 | 0.866–0.866 | n/a |
| GPU voxelPerAxisStore | 0.230 | 0.230–0.230 | n/a |
| GPU voxelSunFaces | 4.921 | 4.921–4.921 | n/a |
| input_to_present mean | 22.435 | 22.435–22.435 | n/a |
| input_to_present p99 | 30.773 | 30.773–30.773 | n/a |
| cursor_to_present mean | 15.135 | 15.135–15.135 | n/a |
| cursor_to_present p99 | 16.644 | 16.644–16.644 | n/a |
| frame_start_to_submit mean | 18.511 | 18.511–18.511 | n/a |
| frame_start_to_submit p99 | 29.885 | 29.885–29.885 | n/a |
| submit_to_present mean | 8.445 | 8.445–8.445 | n/a |
| submit_to_present p99 | 10.150 | 10.150–10.150 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 15 of each run excluded | 45 | 27.076 | 36.293 | 37.824 | 37.824 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.90 | 1.90–1.90 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 60 / 60 | 0 | 60 | 45.000 (0.000) | 13168 / 0 (59) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 45 / 45 | 0 | 0.00% (0-3) | 4=4 5=9 6=2 7=4 8=5 9=3 10=8 11=6 13=4 | 0.0004 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 3 | 5.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 41943040 | 62914560.0 |
| bufferStagedPatches | 44.000 | 44.000–44.000 | 47 | 2646.0 |
| bufferStagedBytes | 16016320.000 | 16016320.000–16016320.000 | 36141320 | 983216996.0 |
| bufferStagedGpuCopies | 44.000 | 44.000–44.000 | 47 | 2646.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 28.000 | 28.000–28.000 | 35 | 1686.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 6.000 | 6.000–6.000 | 6 | 359.0 |
| draws | 11.000 | 11.000–11.000 | 11 | 660.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 757.4 | 757.4–757.4 |
