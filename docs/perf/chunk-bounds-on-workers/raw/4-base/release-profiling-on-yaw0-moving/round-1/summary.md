| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 25.360 | 25.360–25.360 | n/a |
| frame p95 | 39.120 | 39.120–39.120 | n/a |
| frame p99 | 52.030 | 52.030–52.030 | n/a |
| steady frame avg | 25.420 | 25.420–25.420 | n/a |
| steady frame p95 | 40.180 | 40.180–40.180 | n/a |
| steady frame p99 | 50.140 | 50.140–50.140 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 6.330 | 6.330–6.330 | n/a |
| frame split RENDER | 7.964 | 7.964–7.964 | n/a |
| frame split GPU | 15.241 | 15.241–15.241 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -4.175 | -4.175–-4.175 | n/a |
| GPU frame commandBufferSpans | 15.241 | 15.241–15.241 | n/a |
| GPU frame envelope | 15.241 | 15.241–15.241 | n/a |
| GPU exclusive stage sum | 41.900 | 41.900–41.900 | n/a |
| GPU bakeSunShadowMap | 0.161 | 0.161–0.161 | n/a |
| GPU buildLightOcclusionGrid | 0.031 | 0.031–0.031 | n/a |
| GPU canvasClear | 0.149 | 0.149–0.149 | n/a |
| GPU cardinalSurfaceFb | 14.881 | 14.881–14.881 | n/a |
| GPU computeLightVolume | 0.353 | 0.353–0.353 | n/a |
| GPU computeSunShadow | 0.039 | 0.039–0.039 | n/a |
| GPU computeVoxelAO | 0.080 | 0.080–0.080 | n/a |
| GPU fbToScreen | 0.044 | 0.044–0.044 | n/a |
| GPU fogToTrixel | 0.016 | 0.016–0.016 | n/a |
| GPU guiToScreen | 0.129 | 0.129–0.129 | n/a |
| GPU lightingToTrixel | 0.039 | 0.039–0.039 | n/a |
| GPU textToTrixel | 0.138 | 0.138–0.138 | n/a |
| GPU trixelToFb | 12.173 | 12.173–12.173 | n/a |
| GPU voxelCardinalElect | 0.794 | 0.794–0.794 | n/a |
| GPU voxelCardinalOcclusion | 1.553 | 1.553–1.553 | n/a |
| GPU voxelCompact | 0.221 | 0.221–0.221 | n/a |
| GPU voxelStage1 | 6.197 | 6.197–6.197 | n/a |
| GPU voxelStage2 | 0.782 | 0.782–0.782 | n/a |
| GPU voxelSunFaces | 4.121 | 4.121–4.121 | n/a |
| input_to_present mean | 29.509 | 29.509–29.509 | n/a |
| input_to_present p99 | 42.960 | 42.960–42.960 | n/a |
| cursor_to_present mean | 25.241 | 25.241–25.241 | n/a |
| cursor_to_present p99 | 37.428 | 37.428–37.428 | n/a |
| frame_start_to_submit mean | 15.215 | 15.215–15.215 | n/a |
| frame_start_to_submit p99 | 28.607 | 28.607–28.607 | n/a |
| submit_to_present mean | 16.774 | 16.774–16.774 | n/a |
| submit_to_present p99 | 25.098 | 25.098–25.098 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 25.422 | 40.185 | 50.142 | 55.225 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.50 | 1.50–1.50 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 4=54 5=45 6=39 7=41 8=46 | 0.0003 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 3 | 5.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 41943040 | 62914560.0 |
| bufferStagedPatches | 6.160 | 6.160–6.160 | 9 | 1847.0 |
| bufferStagedBytes | 16161632.071 | 16161632.071–16161632.071 | 36140776 | 4865625816.0 |
| bufferStagedGpuCopies | 9.818 | 9.818–9.818 | 14 | 2711.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 13.124 | 13.124–13.124 | 15 | 3936.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 335.8 | 335.8–335.8 |
