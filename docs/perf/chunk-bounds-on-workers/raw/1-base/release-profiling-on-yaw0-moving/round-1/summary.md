| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 18.440 | 18.440–18.440 | n/a |
| frame p95 | 25.520 | 25.520–25.520 | n/a |
| frame p99 | 29.160 | 29.160–29.160 | n/a |
| steady frame avg | 16.350 | 16.350–16.350 | n/a |
| steady frame p95 | 16.580 | 16.580–16.580 | n/a |
| steady frame p99 | 16.770 | 16.770–16.770 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 4.039 | 4.039–4.039 | n/a |
| frame split RENDER | 6.273 | 6.273–6.273 | n/a |
| frame split GPU | 11.425 | 11.425–11.425 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -3.294 | -3.294–-3.294 | n/a |
| GPU frame commandBufferSpans | 11.425 | 11.425–11.425 | n/a |
| GPU frame envelope | 11.425 | 11.425–11.425 | n/a |
| GPU exclusive stage sum | 31.370 | 31.370–31.370 | n/a |
| GPU bakeSunShadowMap | 0.136 | 0.136–0.136 | n/a |
| GPU buildLightOcclusionGrid | 0.019 | 0.019–0.019 | n/a |
| GPU canvasClear | 0.131 | 0.131–0.131 | n/a |
| GPU cardinalSurfaceFb | 11.152 | 11.152–11.152 | n/a |
| GPU computeLightVolume | 0.306 | 0.306–0.306 | n/a |
| GPU computeSunShadow | 0.041 | 0.041–0.041 | n/a |
| GPU computeVoxelAO | 0.062 | 0.062–0.062 | n/a |
| GPU fbToScreen | 0.033 | 0.033–0.033 | n/a |
| GPU fogToTrixel | 0.013 | 0.013–0.013 | n/a |
| GPU guiToScreen | 0.097 | 0.097–0.097 | n/a |
| GPU lightingToTrixel | 0.039 | 0.039–0.039 | n/a |
| GPU textToTrixel | 0.119 | 0.119–0.119 | n/a |
| GPU trixelToFb | 9.090 | 9.090–9.090 | n/a |
| GPU voxelCardinalElect | 0.584 | 0.584–0.584 | n/a |
| GPU voxelCardinalOcclusion | 1.172 | 1.172–1.172 | n/a |
| GPU voxelCompact | 0.170 | 0.170–0.170 | n/a |
| GPU voxelStage1 | 4.451 | 4.451–4.451 | n/a |
| GPU voxelStage2 | 0.567 | 0.567–0.567 | n/a |
| GPU voxelSunFaces | 3.188 | 3.188–3.188 | n/a |
| input_to_present mean | 22.090 | 22.090–22.090 | n/a |
| input_to_present p99 | 33.618 | 33.618–33.618 | n/a |
| cursor_to_present mean | 18.113 | 18.113–18.113 | n/a |
| cursor_to_present p99 | 18.564 | 18.564–18.564 | n/a |
| frame_start_to_submit mean | 9.964 | 9.964–9.964 | n/a |
| frame_start_to_submit p99 | 10.313 | 10.313–10.313 | n/a |
| submit_to_present mean | 11.867 | 11.867–11.867 | n/a |
| submit_to_present p99 | 12.302 | 12.302–12.302 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 16.347 | 16.577 | 16.773 | 16.946 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.10 | 1.10–1.10 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 4=35 5=28 6=28 7=26 8=23 9=18 10=21 11=12 12=17 13=17 | 0.0006 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 3 | 5.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 41943040 | 62914560.0 |
| bufferStagedPatches | 6.040 | 6.040–6.040 | 9 | 1814.0 |
| bufferStagedBytes | 16036235.289 | 16036235.289–16036235.289 | 36140776 | 4831124132.0 |
| bufferStagedGpuCopies | 9.138 | 9.138–9.138 | 13 | 2551.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 13.036 | 13.036–13.036 | 15 | 3910.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 335.8 | 335.8–335.8 |
