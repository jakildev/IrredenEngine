| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 19.020 | 19.020–19.020 | n/a |
| frame p95 | 26.030 | 26.030–26.030 | n/a |
| frame p99 | 30.690 | 30.690–30.690 | n/a |
| steady frame avg | 16.660 | 16.660–16.660 | n/a |
| steady frame p95 | 17.370 | 17.370–17.370 | n/a |
| steady frame p99 | 19.070 | 19.070–19.070 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 4.384 | 4.384–4.384 | n/a |
| frame split RENDER | 6.669 | 6.669–6.669 | n/a |
| frame split GPU | 11.425 | 11.425–11.425 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -3.457 | -3.457–-3.457 | n/a |
| GPU frame commandBufferSpans | 11.425 | 11.425–11.425 | n/a |
| GPU frame envelope | 11.425 | 11.425–11.425 | n/a |
| GPU exclusive stage sum | 31.400 | 31.400–31.400 | n/a |
| GPU bakeSunShadowMap | 0.134 | 0.134–0.134 | n/a |
| GPU buildLightOcclusionGrid | 0.020 | 0.020–0.020 | n/a |
| GPU canvasClear | 0.130 | 0.130–0.130 | n/a |
| GPU cardinalSurfaceFb | 11.143 | 11.143–11.143 | n/a |
| GPU computeLightVolume | 0.301 | 0.301–0.301 | n/a |
| GPU computeSunShadow | 0.039 | 0.039–0.039 | n/a |
| GPU computeVoxelAO | 0.062 | 0.062–0.062 | n/a |
| GPU fbToScreen | 0.034 | 0.034–0.034 | n/a |
| GPU fogToTrixel | 0.013 | 0.013–0.013 | n/a |
| GPU guiToScreen | 0.097 | 0.097–0.097 | n/a |
| GPU lightingToTrixel | 0.038 | 0.038–0.038 | n/a |
| GPU textToTrixel | 0.138 | 0.138–0.138 | n/a |
| GPU trixelToFb | 9.100 | 9.100–9.100 | n/a |
| GPU voxelCardinalElect | 0.579 | 0.579–0.579 | n/a |
| GPU voxelCardinalOcclusion | 1.170 | 1.170–1.170 | n/a |
| GPU voxelCompact | 0.181 | 0.181–0.181 | n/a |
| GPU voxelStage1 | 4.472 | 4.472–4.472 | n/a |
| GPU voxelStage2 | 0.565 | 0.565–0.565 | n/a |
| GPU voxelSunFaces | 3.185 | 3.185–3.185 | n/a |
| input_to_present mean | 22.555 | 22.555–22.555 | n/a |
| input_to_present p99 | 25.010 | 25.010–25.010 | n/a |
| cursor_to_present mean | 18.568 | 18.568–18.568 | n/a |
| cursor_to_present p99 | 19.673 | 19.673–19.673 | n/a |
| frame_start_to_submit mean | 10.680 | 10.680–10.680 | n/a |
| frame_start_to_submit p99 | 13.093 | 13.093–13.093 | n/a |
| submit_to_present mean | 11.851 | 11.851–11.851 | n/a |
| submit_to_present p99 | 12.343 | 12.343–12.343 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 16.660 | 17.374 | 19.066 | 20.743 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.10 | 1.10–1.10 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 4=6 5=11 6=17 7=18 8=12 9=29 10=33 11=28 12=41 13=30 | 0.0004 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 3 | 5.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 41943040 | 62914560.0 |
| bufferStagedPatches | 6.013 | 6.013–6.013 | 9 | 1806.0 |
| bufferStagedBytes | 16008436.889 | 16008436.889–16008436.889 | 36140776 | 4822706788.0 |
| bufferStagedGpuCopies | 9.053 | 9.053–9.053 | 14 | 2540.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 13.009 | 13.009–13.009 | 15 | 3902.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 335.8 | 335.8–335.8 |
