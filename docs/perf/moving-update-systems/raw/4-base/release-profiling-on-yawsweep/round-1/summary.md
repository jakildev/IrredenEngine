| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 11.780 | 11.780–11.780 | n/a |
| frame p95 | 13.940 | 13.940–13.940 | n/a |
| frame p99 | 15.390 | 15.390–15.390 | n/a |
| steady frame avg | 12.020 | 12.020–12.020 | n/a |
| steady frame p95 | 14.030 | 14.030–14.030 | n/a |
| steady frame p99 | 15.390 | 15.390–15.390 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.042 | 0.042–0.042 | n/a |
| frame split RENDER | 3.161 | 3.161–3.161 | n/a |
| frame split GPU | 9.809 | 9.809–9.809 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -1.230 | -1.230–-1.230 | n/a |
| GPU frame commandBufferSpans | 9.809 | 9.809–9.809 | n/a |
| GPU frame envelope | 9.809 | 9.809–9.809 | n/a |
| GPU exclusive stage sum | 30.079 | 30.079–30.079 | n/a |
| GPU bakeSunShadowMap | 0.101 | 0.101–0.101 | n/a |
| GPU buildLightOcclusionGrid | 0.018 | 0.018–0.018 | n/a |
| GPU canvasClear | 0.240 | 0.240–0.240 | n/a |
| GPU cardinalSurfaceFb | 11.868 | 11.868–11.868 | n/a |
| GPU computeLightVolume | 0.227 | 0.227–0.227 | n/a |
| GPU computeSunShadow | 0.024 | 0.024–0.024 | n/a |
| GPU computeVoxelAO | 0.017 | 0.017–0.017 | n/a |
| GPU computeVoxelAoPerAxis | 0.036 | 0.036–0.036 | n/a |
| GPU fbToScreen | 0.030 | 0.030–0.030 | n/a |
| GPU fogToTrixel | 0.013 | 0.013–0.013 | n/a |
| GPU guiToScreen | 0.094 | 0.094–0.094 | n/a |
| GPU lightingOverflow | 0.026 | 0.026–0.026 | n/a |
| GPU lightingToTrixel | 0.012 | 0.012–0.012 | n/a |
| GPU perAxisCellCompact | 0.091 | 0.091–0.091 | n/a |
| GPU perAxisSurfaceFb | 1.880 | 1.880–1.880 | n/a |
| GPU textToTrixel | 0.076 | 0.076–0.076 | n/a |
| GPU trixelToFb | 0.806 | 0.806–0.806 | n/a |
| GPU voxelCardinalElect | 0.576 | 0.576–0.576 | n/a |
| GPU voxelCardinalOcclusion | 1.221 | 1.221–1.221 | n/a |
| GPU voxelCompact | 0.252 | 0.252–0.252 | n/a |
| GPU voxelPerAxisFinalize | 0.561 | 0.561–0.561 | n/a |
| GPU voxelPerAxisOverflow | 2.417 | 2.417–2.417 | n/a |
| GPU voxelPerAxisStore | 0.277 | 0.277–0.277 | n/a |
| GPU voxelStage1 | 5.130 | 5.130–5.130 | n/a |
| GPU voxelStage2 | 0.529 | 0.529–0.529 | n/a |
| GPU voxelSunFaces | 3.558 | 3.558–3.558 | n/a |
| input_to_present mean | 17.060 | 17.060–17.060 | n/a |
| input_to_present p99 | 29.467 | 29.467–29.467 | n/a |
| cursor_to_present mean | 13.783 | 13.783–13.783 | n/a |
| cursor_to_present p99 | 18.759 | 18.759–18.759 | n/a |
| frame_start_to_submit mean | 3.540 | 3.540–3.540 | n/a |
| frame_start_to_submit p99 | 7.208 | 7.208–7.208 | n/a |
| submit_to_present mean | 10.368 | 10.368–10.368 | n/a |
| submit_to_present p99 | 13.565 | 13.565–13.565 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 12.023 | 14.033 | 15.388 | 19.047 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.70 | 0.70–0.70 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (358.800) | 103760 / 0 (295) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 88.89% (0-3) | 0=57 1=57 2=48 3=38 9=10 10=8 11=7 | 0.0006 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 44.844 | 44.844–44.844 | 46 | 13439.0 |
| bufferStagedBytes | 1834331.147 | 1834331.147–1834331.147 | 2129116 | 542500332.0 |
| bufferStagedGpuCopies | 44.844 | 44.844–44.844 | 46 | 13439.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 31.782 | 31.782–31.782 | 35 | 9513.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 5.738 | 5.738–5.738 | 6 | 1716.0 |
| draws | 10.907 | 10.907–10.907 | 11 | 3272.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 746.9 | 746.9–746.9 |
