| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 9.180 | 9.180–9.180 | n/a |
| frame p95 | 9.650 | 9.650–9.650 | n/a |
| frame p99 | 10.330 | 10.330–10.330 | n/a |
| steady frame avg | 9.210 | 9.210–9.210 | n/a |
| steady frame p95 | 9.650 | 9.650–9.650 | n/a |
| steady frame p99 | 10.330 | 10.330–10.330 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.017 | 0.017–0.017 | n/a |
| frame split RENDER | 1.038 | 1.038–1.038 | n/a |
| frame split GPU | 8.494 | 8.494–8.494 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -0.372 | -0.372–-0.372 | n/a |
| GPU frame commandBufferSpans | 8.494 | 8.494–8.494 | n/a |
| GPU frame envelope | 8.494 | 8.494–8.494 | n/a |
| GPU exclusive stage sum | 9.340 | 9.340–9.340 | n/a |
| GPU bakeSunShadowMap | 0.105 | 0.105–0.105 | n/a |
| GPU buildLightOcclusionGrid | 0.019 | 0.019–0.019 | n/a |
| GPU canvasClear | 0.140 | 0.140–0.140 | n/a |
| GPU computeLightVolume | 0.266 | 0.266–0.266 | n/a |
| GPU computeSunShadow | 0.028 | 0.028–0.028 | n/a |
| GPU computeVoxelAO | 0.014 | 0.014–0.014 | n/a |
| GPU computeVoxelAoPerAxis | 0.034 | 0.034–0.034 | n/a |
| GPU fbToScreen | 0.031 | 0.031–0.031 | n/a |
| GPU fogToTrixel | 0.016 | 0.016–0.016 | n/a |
| GPU guiToScreen | 0.101 | 0.101–0.101 | n/a |
| GPU lightingOverflow | 0.034 | 0.034–0.034 | n/a |
| GPU lightingToTrixel | 0.015 | 0.015–0.015 | n/a |
| GPU perAxisCellCompact | 0.087 | 0.087–0.087 | n/a |
| GPU perAxisSurfaceFb | 1.964 | 1.964–1.964 | n/a |
| GPU textToTrixel | 0.121 | 0.121–0.121 | n/a |
| GPU trixelToFb | 0.479 | 0.479–0.479 | n/a |
| GPU voxelCompact | 0.212 | 0.212–0.212 | n/a |
| GPU voxelPerAxisFinalize | 0.594 | 0.594–0.594 | n/a |
| GPU voxelPerAxisOverflow | 2.272 | 2.272–2.272 | n/a |
| GPU voxelPerAxisStore | 0.324 | 0.324–0.324 | n/a |
| GPU voxelSunFaces | 2.486 | 2.486–2.486 | n/a |
| input_to_present mean | 13.902 | 13.902–13.902 | n/a |
| input_to_present p99 | 20.398 | 20.398–20.398 | n/a |
| cursor_to_present mean | 9.776 | 9.776–9.776 | n/a |
| cursor_to_present p99 | 11.244 | 11.244–11.244 | n/a |
| frame_start_to_submit mean | 1.254 | 1.254–1.254 | n/a |
| frame_start_to_submit p99 | 2.299 | 2.299–2.299 | n/a |
| submit_to_present mean | 8.588 | 8.588–8.588 | n/a |
| submit_to_present p99 | 9.913 | 9.913–9.913 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 9.211 | 9.649 | 10.335 | 10.704 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.60 | 0.60–0.60 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 45.000 (0.000) | 51719 / 0 (299) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 4=45 5=62 6=30 7=36 8=49 10=1 13=2 | 0.0002 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 44.884 | 44.884–44.884 | 46 | 13458.0 |
| bufferStagedBytes | 1413862.933 | 1413862.933–1413862.933 | 2129116 | 418535176.0 |
| bufferStagedGpuCopies | 44.884 | 44.884–44.884 | 46 | 13458.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 31.711 | 31.711–31.711 | 35 | 9504.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 5.649 | 5.649–5.649 | 6 | 1693.0 |
| draws | 11.000 | 11.000–11.000 | 11 | 3300.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 741.4 | 741.4–741.4 |
