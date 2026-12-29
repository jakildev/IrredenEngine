| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 16.920 | 16.920–16.920 | n/a |
| frame p95 | 23.430 | 23.430–23.430 | n/a |
| frame p99 | 37.750 | 37.750–37.750 | n/a |
| steady frame avg | 14.850 | 14.850–14.850 | n/a |
| steady frame p95 | 22.820 | 22.820–22.820 | n/a |
| steady frame p99 | 29.510 | 29.510–29.510 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 4.535 | 4.535–4.535 | n/a |
| frame split RENDER | 4.693 | 4.693–4.693 | n/a |
| frame split GPU | 9.953 | 9.953–9.953 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -2.259 | -2.259–-2.259 | n/a |
| GPU frame commandBufferSpans | 9.953 | 9.953–9.953 | n/a |
| GPU frame envelope | 9.953 | 9.953–9.953 | n/a |
| GPU exclusive stage sum | 28.940 | 28.940–28.940 | n/a |
| GPU bakeSunShadowMap | 0.114 | 0.114–0.114 | n/a |
| GPU buildLightOcclusionGrid | 0.018 | 0.018–0.018 | n/a |
| GPU canvasClear | 0.140 | 0.140–0.140 | n/a |
| GPU cardinalSurfaceFb | 10.886 | 10.886–10.886 | n/a |
| GPU computeLightVolume | 0.291 | 0.291–0.291 | n/a |
| GPU computeSunShadow | 0.038 | 0.038–0.038 | n/a |
| GPU computeVoxelAO | 0.019 | 0.019–0.019 | n/a |
| GPU computeVoxelAoPerAxis | 0.050 | 0.050–0.050 | n/a |
| GPU fbToScreen | 0.029 | 0.029–0.029 | n/a |
| GPU fogToTrixel | 0.014 | 0.014–0.014 | n/a |
| GPU guiToScreen | 0.098 | 0.098–0.098 | n/a |
| GPU lightingOverflow | 0.039 | 0.039–0.039 | n/a |
| GPU lightingToTrixel | 0.015 | 0.015–0.015 | n/a |
| GPU perAxisCellCompact | 0.099 | 0.099–0.099 | n/a |
| GPU perAxisSurfaceFb | 1.750 | 1.750–1.750 | n/a |
| GPU textToTrixel | 0.129 | 0.129–0.129 | n/a |
| GPU trixelToFb | 0.390 | 0.390–0.390 | n/a |
| GPU voxelCardinalElect | 0.613 | 0.613–0.613 | n/a |
| GPU voxelCardinalOcclusion | 1.282 | 1.282–1.282 | n/a |
| GPU voxelCompact | 0.260 | 0.260–0.260 | n/a |
| GPU voxelPerAxisFinalize | 0.581 | 0.581–0.581 | n/a |
| GPU voxelPerAxisOverflow | 2.369 | 2.369–2.369 | n/a |
| GPU voxelPerAxisStore | 0.273 | 0.273–0.273 | n/a |
| GPU voxelStage1 | 5.242 | 5.242–5.242 | n/a |
| GPU voxelStage2 | 0.693 | 0.693–0.693 | n/a |
| GPU voxelSunFaces | 3.507 | 3.507–3.507 | n/a |
| input_to_present mean | 21.089 | 21.089–21.089 | n/a |
| input_to_present p99 | 32.114 | 32.114–32.114 | n/a |
| cursor_to_present mean | 15.078 | 15.078–15.078 | n/a |
| cursor_to_present p99 | 17.656 | 17.656–17.656 | n/a |
| frame_start_to_submit mean | 8.829 | 8.829–8.829 | n/a |
| frame_start_to_submit p99 | 17.944 | 17.944–17.944 | n/a |
| submit_to_present mean | 10.501 | 10.501–10.501 | n/a |
| submit_to_present p99 | 12.874 | 12.874–12.874 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 14.852 | 22.820 | 29.506 | 32.442 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.00 | 1.00–1.00 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (358.800) | 101880 / 0 (295) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 4=21 5=17 6=16 7=29 8=31 9=24 10=24 11=20 12=21 13=22 | 0.0005 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 3 | 6.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 41943040 | 67108864.0 |
| bufferStagedPatches | 43.880 | 43.880–43.880 | 47 | 13144.0 |
| bufferStagedBytes | 16204722.080 | 16204722.080–16204722.080 | 36140776 | 4849468964.0 |
| bufferStagedGpuCopies | 45.076 | 45.076–45.076 | 62 | 13680.0 |
| bufferStagedIndexBytes | 444352.284 | 444352.284–444352.284 | 3916032 | 211468544.0 |
| bufferFullReplacements | 28.564 | 28.564–28.564 | 35 | 8524.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 5.907 | 5.907–5.907 | 6 | 1776.0 |
| draws | 10.907 | 10.907–10.907 | 11 | 3272.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 766.9 | 766.9–766.9 |
