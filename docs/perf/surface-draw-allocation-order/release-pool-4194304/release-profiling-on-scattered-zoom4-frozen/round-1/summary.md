| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 50.860 | 50.860–50.860 | n/a |
| frame p95 | 60.640 | 60.640–60.640 | n/a |
| frame p99 | 67.690 | 67.690–67.690 | n/a |
| steady frame avg | 52.220 | 52.220–52.220 | n/a |
| steady frame p95 | 60.640 | 60.640–60.640 | n/a |
| steady frame p99 | 67.690 | 67.690–67.690 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.058 | 0.058–0.058 | n/a |
| frame split RENDER | 2.240 | 2.240–2.240 | n/a |
| frame split GPU | 49.153 | 49.153–49.153 | n/a |
| frame split Pacing | 0.115 | 0.115–0.115 | n/a |
| frame split Remainder | -0.701 | -0.701–-0.701 | n/a |
| GPU frame commandBufferSpans | 49.153 | 49.153–49.153 | n/a |
| GPU frame envelope | 49.153 | 49.153–49.153 | n/a |
| GPU exclusive stage sum | 50.245 | 50.245–50.245 | n/a |
| GPU bakeSunShadowMap | 2.213 | 2.213–2.213 | n/a |
| GPU buildLightOcclusionGrid | 0.016 | 0.016–0.016 | n/a |
| GPU canvasClear | 0.132 | 0.132–0.132 | n/a |
| GPU computeLightVolume | 0.493 | 0.493–0.493 | n/a |
| GPU computeSunShadow | 0.034 | 0.034–0.034 | n/a |
| GPU computeVoxelAO | 0.015 | 0.015–0.015 | n/a |
| GPU computeVoxelAoPerAxis | 0.253 | 0.253–0.253 | n/a |
| GPU fbToScreen | 0.029 | 0.029–0.029 | n/a |
| GPU fogToTrixel | 0.014 | 0.014–0.014 | n/a |
| GPU guiToScreen | 0.093 | 0.093–0.093 | n/a |
| GPU lightingOverflow | 0.034 | 0.034–0.034 | n/a |
| GPU lightingToTrixel | 0.014 | 0.014–0.014 | n/a |
| GPU perAxisCellCompact | 0.088 | 0.088–0.088 | n/a |
| GPU perAxisSurfaceFb | 37.105 | 37.105–37.105 | n/a |
| GPU textToTrixel | 0.134 | 0.134–0.134 | n/a |
| GPU trixelToFb | 2.279 | 2.279–2.279 | n/a |
| GPU voxelCompact | 0.237 | 0.237–0.237 | n/a |
| GPU voxelPerAxisFinalize | 0.682 | 0.682–0.682 | n/a |
| GPU voxelPerAxisOverflow | 2.326 | 2.326–2.326 | n/a |
| GPU voxelPerAxisStore | 0.380 | 0.380–0.380 | n/a |
| GPU voxelSunFaces | 3.674 | 3.674–3.674 | n/a |
| input_to_present mean | 55.145 | 55.145–55.145 | n/a |
| input_to_present p99 | 70.819 | 70.819–70.819 | n/a |
| cursor_to_present mean | 55.128 | 55.128–55.128 | n/a |
| cursor_to_present p99 | 70.803 | 70.803–70.803 | n/a |
| frame_start_to_submit mean | 5.902 | 5.902–5.902 | n/a |
| frame_start_to_submit p99 | 19.670 | 19.670–19.670 | n/a |
| submit_to_present mean | 49.953 | 49.953–49.953 | n/a |
| submit_to_present p99 | 67.571 | 67.571–67.571 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 15 of each run excluded | 45 | 52.217 | 60.641 | 67.685 | 67.685 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 3.10 | 3.10–3.10 | 4 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 60 / 60 | 0 | 60 | 45.000 (0.000) | 51719 / 0 (59) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 45 / 45 | 1 | 0.00% (0-3) | 9=8 10=6 11=6 12=21 13=4 | 0.0003 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 44.311 | 44.311–44.311 | 46 | 2645.0 |
| bufferStagedBytes | 954993.156 | 954993.156–954993.156 | 2129116 | 47445084.0 |
| bufferStagedGpuCopies | 44.311 | 44.311–44.311 | 46 | 2645.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 31.000 | 31.000–31.000 | 35 | 1829.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 5.733 | 5.733–5.733 | 6 | 346.0 |
| draws | 11.000 | 11.000–11.000 | 11 | 660.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 942.9 | 942.9–942.9 |
