| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 27.670 | 27.670–27.670 | n/a |
| frame p95 | 30.290 | 30.290–30.290 | n/a |
| frame p99 | 39.490 | 39.490–39.490 | n/a |
| steady frame avg | 26.600 | 26.600–26.600 | n/a |
| steady frame p95 | 30.290 | 30.290–30.290 | n/a |
| steady frame p99 | 35.410 | 35.410–35.410 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 8.994 | 8.994–8.994 | n/a |
| frame split RENDER | 5.735 | 5.735–5.735 | n/a |
| frame split GPU | 11.376 | 11.376–11.376 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 1.561 | 1.561–1.561 | n/a |
| GPU frame commandBufferSpans | 11.376 | 11.376–11.376 | n/a |
| GPU frame envelope | 11.376 | 11.376–11.376 | n/a |
| GPU exclusive stage sum | 31.382 | 31.382–31.382 | n/a |
| GPU bakeSunShadowMap | 0.122 | 0.122–0.122 | n/a |
| GPU canvasClear | 0.140 | 0.140–0.140 | n/a |
| GPU cardinalSurfaceFb | 11.137 | 11.137–11.137 | n/a |
| GPU computeLightVolume | 0.286 | 0.286–0.286 | n/a |
| GPU computeSunShadow | 0.033 | 0.033–0.033 | n/a |
| GPU computeVoxelAO | 0.052 | 0.052–0.052 | n/a |
| GPU fbToScreen | 0.032 | 0.032–0.032 | n/a |
| GPU fogToTrixel | 0.013 | 0.013–0.013 | n/a |
| GPU guiToScreen | 0.095 | 0.095–0.095 | n/a |
| GPU lightingToTrixel | 0.035 | 0.035–0.035 | n/a |
| GPU textToTrixel | 0.103 | 0.103–0.103 | n/a |
| GPU trixelToFb | 9.190 | 9.190–9.190 | n/a |
| GPU voxelCardinalElect | 0.575 | 0.575–0.575 | n/a |
| GPU voxelCardinalOcclusion | 1.173 | 1.173–1.173 | n/a |
| GPU voxelCompact | 0.195 | 0.195–0.195 | n/a |
| GPU voxelStage1 | 4.473 | 4.473–4.473 | n/a |
| GPU voxelStage2 | 0.533 | 0.533–0.533 | n/a |
| GPU voxelSunFaces | 3.196 | 3.196–3.196 | n/a |
| input_to_present mean | 23.066 | 23.066–23.066 | n/a |
| input_to_present p99 | 26.365 | 26.365–26.365 | n/a |
| cursor_to_present mean | 17.552 | 17.552–17.552 | n/a |
| cursor_to_present p99 | 18.813 | 18.813–18.813 | n/a |
| frame_start_to_submit mean | 14.649 | 14.649–14.649 | n/a |
| frame_start_to_submit p99 | 23.529 | 23.529–23.529 | n/a |
| submit_to_present mean | 11.837 | 11.837–11.837 | n/a |
| submit_to_present p99 | 12.601 | 12.601–12.601 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 26.600 | 30.287 | 35.413 | 37.302 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.60 | 1.60–1.60 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | 0.00% (0-3) | 4=45 5=49 6=45 7=40 8=46 | 0.0004 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 3 | 5.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 41943040 | 62914560.0 |
| bufferStagedPatches | 6.000 | 6.000–6.000 | 9 | 1803.0 |
| bufferStagedBytes | 15996152.604 | 15996152.604–15996152.604 | 36140776 | 4819758504.0 |
| bufferStagedGpuCopies | 9.618 | 9.618–9.618 | 12 | 2694.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 13.000 | 13.000–13.000 | 13 | 3900.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 335.8 | 335.8–335.8 |
