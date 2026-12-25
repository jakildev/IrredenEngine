| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 10.450 | 10.450–10.450 | n/a |
| frame p95 | 12.010 | 12.010–12.010 | n/a |
| frame p99 | 12.720 | 12.720–12.720 | n/a |
| steady frame avg | 10.660 | 10.660–10.660 | n/a |
| steady frame p95 | 12.070 | 12.070–12.070 | n/a |
| steady frame p99 | 12.720 | 12.720–12.720 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.018 | 0.018–0.018 | n/a |
| frame split RENDER | 1.029 | 1.029–1.029 | n/a |
| frame split GPU | 9.752 | 9.752–9.752 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -0.352 | -0.352–-0.352 | n/a |
| GPU frame commandBufferSpans | 9.752 | 9.752–9.752 | n/a |
| GPU frame envelope | 9.752 | 9.752–9.752 | n/a |
| GPU exclusive stage sum | 29.873 | 29.873–29.873 | n/a |
| GPU bakeSunShadowMap | 0.107 | 0.107–0.107 | n/a |
| GPU buildLightOcclusionGrid | 0.019 | 0.019–0.019 | n/a |
| GPU canvasClear | 0.132 | 0.132–0.132 | n/a |
| GPU cardinalSurfaceFb | 11.925 | 11.925–11.925 | n/a |
| GPU computeLightVolume | 0.259 | 0.259–0.259 | n/a |
| GPU computeSunShadow | 0.027 | 0.027–0.027 | n/a |
| GPU computeVoxelAO | 0.014 | 0.014–0.014 | n/a |
| GPU computeVoxelAoPerAxis | 0.037 | 0.037–0.037 | n/a |
| GPU fbToScreen | 0.033 | 0.033–0.033 | n/a |
| GPU fogToTrixel | 0.016 | 0.016–0.016 | n/a |
| GPU guiToScreen | 0.098 | 0.098–0.098 | n/a |
| GPU lightingOverflow | 0.037 | 0.037–0.037 | n/a |
| GPU lightingToTrixel | 0.015 | 0.015–0.015 | n/a |
| GPU perAxisCellCompact | 0.105 | 0.105–0.105 | n/a |
| GPU perAxisSurfaceFb | 1.903 | 1.903–1.903 | n/a |
| GPU textToTrixel | 0.113 | 0.113–0.113 | n/a |
| GPU trixelToFb | 0.527 | 0.527–0.527 | n/a |
| GPU voxelCardinalElect | 0.579 | 0.579–0.579 | n/a |
| GPU voxelCardinalOcclusion | 1.177 | 1.177–1.177 | n/a |
| GPU voxelCompact | 0.225 | 0.225–0.225 | n/a |
| GPU voxelPerAxisFinalize | 0.589 | 0.589–0.589 | n/a |
| GPU voxelPerAxisOverflow | 2.393 | 2.393–2.393 | n/a |
| GPU voxelPerAxisStore | 0.320 | 0.320–0.320 | n/a |
| GPU voxelStage1 | 5.184 | 5.184–5.184 | n/a |
| GPU voxelStage2 | 0.530 | 0.530–0.530 | n/a |
| GPU voxelSunFaces | 3.508 | 3.508–3.508 | n/a |
| input_to_present mean | 15.099 | 15.099–15.099 | n/a |
| input_to_present p99 | 25.575 | 25.575–25.575 | n/a |
| cursor_to_present mean | 11.277 | 11.277–11.277 | n/a |
| cursor_to_present p99 | 14.577 | 14.577–14.577 | n/a |
| frame_start_to_submit mean | 1.321 | 1.321–1.321 | n/a |
| frame_start_to_submit p99 | 3.266 | 3.266–3.266 | n/a |
| submit_to_present mean | 10.015 | 10.015–10.015 | n/a |
| submit_to_present p99 | 12.175 | 12.175–12.175 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 10.656 | 12.073 | 12.721 | 13.903 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.60 | 0.60–0.60 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (358.800) | 103760 / 0 (296) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 4=45 5=38 6=44 7=45 8=52 12=1 | 0.0003 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 44.409 | 44.409–44.409 | 46 | 13332.0 |
| bufferStagedBytes | 1441887.378 | 1441887.378–1441887.378 | 2129116 | 439598448.0 |
| bufferStagedGpuCopies | 44.409 | 44.409–44.409 | 46 | 13332.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 31.520 | 31.520–31.520 | 35 | 9456.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 5.707 | 5.707–5.707 | 6 | 1710.0 |
| draws | 10.907 | 10.907–10.907 | 11 | 3272.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 746.9 | 746.9–746.9 |
