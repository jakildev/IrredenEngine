| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 13.160 | 13.160–13.160 | n/a |
| frame p95 | 14.510 | 14.510–14.510 | n/a |
| frame p99 | 14.670 | 14.670–14.670 | n/a |
| steady frame avg | 12.950 | 12.950–12.950 | n/a |
| steady frame p95 | 14.440 | 14.440–14.440 | n/a |
| steady frame p99 | 14.670 | 14.670–14.670 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.022 | 0.022–0.022 | n/a |
| frame split RENDER | 3.645 | 3.645–3.645 | n/a |
| frame split GPU | 11.212 | 11.212–11.212 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -1.722 | -1.722–-1.722 | n/a |
| GPU frame commandBufferSpans | 11.212 | 11.212–11.212 | n/a |
| GPU frame envelope | 11.212 | 11.212–11.212 | n/a |
| GPU exclusive stage sum | 30.425 | 30.425–30.425 | n/a |
| GPU bakeSunShadowMap | 0.116 | 0.116–0.116 | n/a |
| GPU buildLightOcclusionGrid | 0.012 | 0.012–0.012 | n/a |
| GPU canvasClear | 0.172 | 0.172–0.172 | n/a |
| GPU cardinalSurfaceFb | 10.668 | 10.668–10.668 | n/a |
| GPU computeLightVolume | 0.278 | 0.278–0.278 | n/a |
| GPU computeSunShadow | 0.034 | 0.034–0.034 | n/a |
| GPU computeVoxelAO | 0.059 | 0.059–0.059 | n/a |
| GPU fbToScreen | 0.032 | 0.032–0.032 | n/a |
| GPU fogToTrixel | 0.012 | 0.012–0.012 | n/a |
| GPU guiToScreen | 0.097 | 0.097–0.097 | n/a |
| GPU lightingToTrixel | 0.034 | 0.034–0.034 | n/a |
| GPU textToTrixel | 0.119 | 0.119–0.119 | n/a |
| GPU trixelToFb | 8.705 | 8.705–8.705 | n/a |
| GPU voxelCardinalElect | 0.557 | 0.557–0.557 | n/a |
| GPU voxelCardinalOcclusion | 1.174 | 1.174–1.174 | n/a |
| GPU voxelCompact | 0.231 | 0.231–0.231 | n/a |
| GPU voxelStage1 | 4.403 | 4.403–4.403 | n/a |
| GPU voxelStage2 | 0.550 | 0.550–0.550 | n/a |
| GPU voxelSunFaces | 3.172 | 3.172–3.172 | n/a |
| input_to_present mean | 17.599 | 17.599–17.599 | n/a |
| input_to_present p99 | 31.221 | 31.221–31.221 | n/a |
| cursor_to_present mean | 14.741 | 14.741–14.741 | n/a |
| cursor_to_present p99 | 17.473 | 17.473–17.473 | n/a |
| frame_start_to_submit mean | 3.336 | 3.336–3.336 | n/a |
| frame_start_to_submit p99 | 5.509 | 5.509–5.509 | n/a |
| submit_to_present mean | 11.460 | 11.460–11.460 | n/a |
| submit_to_present p99 | 12.236 | 12.236–12.236 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 12.947 | 14.439 | 14.672 | 14.765 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.80 | 0.80–0.80 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 4=1 9=58 10=104 11=15 12=30 13=17 | 0.0002 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 5.067 | 5.067–5.067 | 8 | 1515.0 |
| bufferStagedBytes | 71908.853 | 71908.853–71908.853 | 2128572 | 17362692.0 |
| bufferStagedGpuCopies | 5.067 | 5.067–5.067 | 8 | 1515.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 13.067 | 13.067–13.067 | 19 | 3915.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.996 | 3.996–3.996 | 4 | 1199.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 319.8 | 319.8–319.8 |
