| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 18.470 | 18.470–18.470 | n/a |
| frame p95 | 25.310 | 25.310–25.310 | n/a |
| frame p99 | 29.300 | 29.300–29.300 | n/a |
| steady frame avg | 16.290 | 16.290–16.290 | n/a |
| steady frame p95 | 16.550 | 16.550–16.550 | n/a |
| steady frame p99 | 16.670 | 16.670–16.670 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 4.050 | 4.050–4.050 | n/a |
| frame split RENDER | 6.284 | 6.284–6.284 | n/a |
| frame split GPU | 11.375 | 11.375–11.375 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -3.241 | -3.241–-3.241 | n/a |
| GPU frame commandBufferSpans | 11.375 | 11.375–11.375 | n/a |
| GPU frame envelope | 11.375 | 11.375–11.375 | n/a |
| GPU exclusive stage sum | 31.244 | 31.244–31.244 | n/a |
| GPU bakeSunShadowMap | 0.136 | 0.136–0.136 | n/a |
| GPU buildLightOcclusionGrid | 0.019 | 0.019–0.019 | n/a |
| GPU canvasClear | 0.131 | 0.131–0.131 | n/a |
| GPU cardinalSurfaceFb | 11.095 | 11.095–11.095 | n/a |
| GPU computeLightVolume | 0.307 | 0.307–0.307 | n/a |
| GPU computeSunShadow | 0.040 | 0.040–0.040 | n/a |
| GPU computeVoxelAO | 0.062 | 0.062–0.062 | n/a |
| GPU fbToScreen | 0.033 | 0.033–0.033 | n/a |
| GPU fogToTrixel | 0.013 | 0.013–0.013 | n/a |
| GPU guiToScreen | 0.095 | 0.095–0.095 | n/a |
| GPU lightingToTrixel | 0.039 | 0.039–0.039 | n/a |
| GPU textToTrixel | 0.139 | 0.139–0.139 | n/a |
| GPU trixelToFb | 9.029 | 9.029–9.029 | n/a |
| GPU voxelCardinalElect | 0.590 | 0.590–0.590 | n/a |
| GPU voxelCardinalOcclusion | 1.175 | 1.175–1.175 | n/a |
| GPU voxelCompact | 0.187 | 0.187–0.187 | n/a |
| GPU voxelStage1 | 4.430 | 4.430–4.430 | n/a |
| GPU voxelStage2 | 0.568 | 0.568–0.568 | n/a |
| GPU voxelSunFaces | 3.155 | 3.155–3.155 | n/a |
| input_to_present mean | 22.098 | 22.098–22.098 | n/a |
| input_to_present p99 | 34.117 | 34.117–34.117 | n/a |
| cursor_to_present mean | 18.080 | 18.080–18.080 | n/a |
| cursor_to_present p99 | 18.516 | 18.516–18.516 | n/a |
| frame_start_to_submit mean | 9.964 | 9.964–9.964 | n/a |
| frame_start_to_submit p99 | 10.408 | 10.408–10.408 | n/a |
| submit_to_present mean | 11.807 | 11.807–11.807 | n/a |
| submit_to_present p99 | 12.235 | 12.235–12.235 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 16.292 | 16.548 | 16.672 | 16.761 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.10 | 1.10–1.10 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 4=18 5=9 6=12 7=18 8=26 9=20 10=31 11=30 12=27 13=34 | 0.0002 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 3 | 5.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 41943040 | 62914560.0 |
| bufferStagedPatches | 6.067 | 6.067–6.067 | 9 | 1818.0 |
| bufferStagedBytes | 16045833.867 | 16045833.867–16045833.867 | 36140776 | 4831186644.0 |
| bufferStagedGpuCopies | 9.169 | 9.169–9.169 | 14 | 2556.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 13.044 | 13.044–13.044 | 15 | 3910.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 335.8 | 335.8–335.8 |
