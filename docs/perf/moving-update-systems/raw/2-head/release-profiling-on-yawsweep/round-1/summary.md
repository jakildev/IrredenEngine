| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 12.460 | 12.460–12.460 | n/a |
| frame p95 | 13.960 | 13.960–13.960 | n/a |
| frame p99 | 15.410 | 15.410–15.410 | n/a |
| steady frame avg | 12.770 | 12.770–12.770 | n/a |
| steady frame p95 | 14.010 | 14.010–14.010 | n/a |
| steady frame p99 | 15.410 | 15.410–15.410 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.019 | 0.019–0.019 | n/a |
| frame split RENDER | 4.269 | 4.269–4.269 | n/a |
| frame split GPU | 10.188 | 10.188–10.188 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -2.014 | -2.014–-2.014 | n/a |
| GPU frame commandBufferSpans | 10.188 | 10.188–10.188 | n/a |
| GPU frame envelope | 10.188 | 10.188–10.188 | n/a |
| GPU exclusive stage sum | 29.412 | 29.412–29.412 | n/a |
| GPU bakeSunShadowMap | 0.101 | 0.101–0.101 | n/a |
| GPU buildLightOcclusionGrid | 0.013 | 0.013–0.013 | n/a |
| GPU canvasClear | 0.140 | 0.140–0.140 | n/a |
| GPU cardinalSurfaceFb | 11.702 | 11.702–11.702 | n/a |
| GPU computeLightVolume | 0.261 | 0.261–0.261 | n/a |
| GPU computeSunShadow | 0.030 | 0.030–0.030 | n/a |
| GPU computeVoxelAO | 0.017 | 0.017–0.017 | n/a |
| GPU computeVoxelAoPerAxis | 0.035 | 0.035–0.035 | n/a |
| GPU fbToScreen | 0.029 | 0.029–0.029 | n/a |
| GPU fogToTrixel | 0.015 | 0.015–0.015 | n/a |
| GPU guiToScreen | 0.093 | 0.093–0.093 | n/a |
| GPU lightingOverflow | 0.034 | 0.034–0.034 | n/a |
| GPU lightingToTrixel | 0.014 | 0.014–0.014 | n/a |
| GPU perAxisCellCompact | 0.085 | 0.085–0.085 | n/a |
| GPU perAxisSurfaceFb | 1.997 | 1.997–1.997 | n/a |
| GPU textToTrixel | 0.119 | 0.119–0.119 | n/a |
| GPU trixelToFb | 0.294 | 0.294–0.294 | n/a |
| GPU voxelCardinalElect | 0.656 | 0.656–0.656 | n/a |
| GPU voxelCardinalOcclusion | 1.176 | 1.176–1.176 | n/a |
| GPU voxelCompact | 0.201 | 0.201–0.201 | n/a |
| GPU voxelPerAxisFinalize | 0.556 | 0.556–0.556 | n/a |
| GPU voxelPerAxisOverflow | 2.378 | 2.378–2.378 | n/a |
| GPU voxelPerAxisStore | 0.298 | 0.298–0.298 | n/a |
| GPU voxelStage1 | 5.093 | 5.093–5.093 | n/a |
| GPU voxelStage2 | 0.561 | 0.561–0.561 | n/a |
| GPU voxelSunFaces | 3.513 | 3.513–3.513 | n/a |
| input_to_present mean | 18.135 | 18.135–18.135 | n/a |
| input_to_present p99 | 30.333 | 30.333–30.333 | n/a |
| cursor_to_present mean | 15.169 | 15.169–15.169 | n/a |
| cursor_to_present p99 | 19.271 | 19.271–19.271 | n/a |
| frame_start_to_submit mean | 4.457 | 4.457–4.457 | n/a |
| frame_start_to_submit p99 | 7.675 | 7.675–7.675 | n/a |
| submit_to_present mean | 10.752 | 10.752–10.752 | n/a |
| submit_to_present p99 | 12.685 | 12.685–12.685 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 12.772 | 14.012 | 15.407 | 17.993 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.70 | 0.70–0.70 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (358.800) | 103760 / 0 (296) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 9=160 10=65 | 0.0001 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 42.849 | 42.849–42.849 | 46 | 12878.0 |
| bufferStagedBytes | 297324.302 | 297324.302–297324.302 | 2129116 | 108155152.0 |
| bufferStagedGpuCopies | 42.849 | 42.849–42.849 | 46 | 12878.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 28.324 | 28.324–28.324 | 35 | 8525.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 5.938 | 5.938–5.938 | 6 | 1783.0 |
| draws | 10.907 | 10.907–10.907 | 11 | 3272.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 746.9 | 746.9–746.9 |
