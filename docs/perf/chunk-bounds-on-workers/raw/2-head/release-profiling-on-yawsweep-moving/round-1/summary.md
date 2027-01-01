| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 15.880 | 15.880–15.880 | n/a |
| frame p95 | 19.010 | 19.010–19.010 | n/a |
| frame p99 | 33.990 | 33.990–33.990 | n/a |
| steady frame avg | 14.040 | 14.040–14.040 | n/a |
| steady frame p95 | 15.370 | 15.370–15.370 | n/a |
| steady frame p99 | 15.450 | 15.450–15.450 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 3.823 | 3.823–3.823 | n/a |
| frame split RENDER | 4.543 | 4.543–4.543 | n/a |
| frame split GPU | 9.924 | 9.924–9.924 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -2.412 | -2.412–-2.412 | n/a |
| GPU frame commandBufferSpans | 9.924 | 9.924–9.924 | n/a |
| GPU frame envelope | 9.924 | 9.924–9.924 | n/a |
| GPU exclusive stage sum | 29.952 | 29.952–29.952 | n/a |
| GPU bakeSunShadowMap | 0.115 | 0.115–0.115 | n/a |
| GPU buildLightOcclusionGrid | 0.017 | 0.017–0.017 | n/a |
| GPU canvasClear | 0.146 | 0.146–0.146 | n/a |
| GPU cardinalSurfaceFb | 11.906 | 11.906–11.906 | n/a |
| GPU computeLightVolume | 0.298 | 0.298–0.298 | n/a |
| GPU computeSunShadow | 0.042 | 0.042–0.042 | n/a |
| GPU computeVoxelAO | 0.019 | 0.019–0.019 | n/a |
| GPU computeVoxelAoPerAxis | 0.049 | 0.049–0.049 | n/a |
| GPU fbToScreen | 0.030 | 0.030–0.030 | n/a |
| GPU fogToTrixel | 0.014 | 0.014–0.014 | n/a |
| GPU guiToScreen | 0.094 | 0.094–0.094 | n/a |
| GPU lightingOverflow | 0.042 | 0.042–0.042 | n/a |
| GPU lightingToTrixel | 0.016 | 0.016–0.016 | n/a |
| GPU perAxisCellCompact | 0.094 | 0.094–0.094 | n/a |
| GPU perAxisSurfaceFb | 1.669 | 1.669–1.669 | n/a |
| GPU textToTrixel | 0.129 | 0.129–0.129 | n/a |
| GPU trixelToFb | 0.333 | 0.333–0.333 | n/a |
| GPU voxelCardinalElect | 0.609 | 0.609–0.609 | n/a |
| GPU voxelCardinalOcclusion | 1.300 | 1.300–1.300 | n/a |
| GPU voxelCompact | 0.264 | 0.264–0.264 | n/a |
| GPU voxelPerAxisFinalize | 0.555 | 0.555–0.555 | n/a |
| GPU voxelPerAxisOverflow | 2.381 | 2.381–2.381 | n/a |
| GPU voxelPerAxisStore | 0.271 | 0.271–0.271 | n/a |
| GPU voxelStage1 | 5.408 | 5.408–5.408 | n/a |
| GPU voxelStage2 | 0.580 | 0.580–0.580 | n/a |
| GPU voxelSunFaces | 3.570 | 3.570–3.570 | n/a |
| input_to_present mean | 20.635 | 20.635–20.635 | n/a |
| input_to_present p99 | 31.770 | 31.770–31.770 | n/a |
| cursor_to_present mean | 14.839 | 14.839–14.839 | n/a |
| cursor_to_present p99 | 16.809 | 16.809–16.809 | n/a |
| frame_start_to_submit mean | 8.017 | 8.017–8.017 | n/a |
| frame_start_to_submit p99 | 8.984 | 8.984–8.984 | n/a |
| submit_to_present mean | 10.398 | 10.398–10.398 | n/a |
| submit_to_present p99 | 12.499 | 12.499–12.499 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 14.042 | 15.366 | 15.445 | 15.461 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.90 | 0.90–0.90 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (358.800) | 96392 / 0 (295) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 4=12 5=25 6=26 7=16 8=24 9=26 10=29 11=28 12=22 13=17 | 0.0003 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 3 | 6.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 41943040 | 67108864.0 |
| bufferStagedPatches | 43.960 | 43.960–43.960 | 47 | 13174.0 |
| bufferStagedBytes | 16251936.089 | 16251936.089–16251936.089 | 36140776 | 4868547396.0 |
| bufferStagedGpuCopies | 45.147 | 45.147–45.147 | 60 | 13708.0 |
| bufferStagedIndexBytes | 444352.284 | 444352.284–444352.284 | 3916032 | 211469568.0 |
| bufferFullReplacements | 28.782 | 28.782–28.782 | 35 | 8599.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 5.858 | 5.858–5.858 | 6 | 1762.0 |
| draws | 10.907 | 10.907–10.907 | 11 | 3272.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 766.9 | 766.9–766.9 |
