| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 18.200 | 18.200–18.200 | n/a |
| frame p95 | 24.830 | 24.830–24.830 | n/a |
| frame p99 | 31.620 | 31.620–31.620 | n/a |
| steady frame avg | 16.970 | 16.970–16.970 | n/a |
| steady frame p95 | 24.700 | 24.700–24.700 | n/a |
| steady frame p99 | 30.180 | 30.180–30.180 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 4.330 | 4.330–4.330 | n/a |
| frame split RENDER | 4.261 | 4.261–4.261 | n/a |
| frame split GPU | 12.838 | 12.838–12.838 | n/a |
| frame split Pacing | 0.002 | 0.002–0.002 | n/a |
| frame split Remainder | -3.235 | -3.235–-3.235 | n/a |
| GPU frame commandBufferSpans | 12.838 | 12.838–12.838 | n/a |
| GPU frame envelope | 12.838 | 12.838–12.838 | n/a |
| GPU exclusive stage sum | 34.700 | 34.700–34.700 | n/a |
| GPU bakeSunShadowMap | 0.149 | 0.149–0.149 | n/a |
| GPU buildLightOcclusionGrid | 0.019 | 0.019–0.019 | n/a |
| GPU canvasClear | 0.136 | 0.136–0.136 | n/a |
| GPU cardinalSurfaceFb | 12.325 | 12.325–12.325 | n/a |
| GPU computeLightVolume | 0.325 | 0.325–0.325 | n/a |
| GPU computeSunShadow | 0.043 | 0.043–0.043 | n/a |
| GPU computeVoxelAO | 0.068 | 0.068–0.068 | n/a |
| GPU fbToScreen | 0.039 | 0.039–0.039 | n/a |
| GPU fogToTrixel | 0.015 | 0.015–0.015 | n/a |
| GPU guiToScreen | 0.108 | 0.108–0.108 | n/a |
| GPU lightingToTrixel | 0.039 | 0.039–0.039 | n/a |
| GPU textToTrixel | 0.133 | 0.133–0.133 | n/a |
| GPU trixelToFb | 10.037 | 10.037–10.037 | n/a |
| GPU voxelCardinalElect | 0.673 | 0.673–0.673 | n/a |
| GPU voxelCardinalOcclusion | 1.275 | 1.275–1.275 | n/a |
| GPU voxelCompact | 0.195 | 0.195–0.195 | n/a |
| GPU voxelStage1 | 5.012 | 5.012–5.012 | n/a |
| GPU voxelStage2 | 0.643 | 0.643–0.643 | n/a |
| GPU voxelSunFaces | 3.467 | 3.467–3.467 | n/a |
| input_to_present mean | 22.665 | 22.665–22.665 | n/a |
| input_to_present p99 | 40.213 | 40.213–40.213 | n/a |
| cursor_to_present mean | 17.985 | 17.985–17.985 | n/a |
| cursor_to_present p99 | 35.917 | 35.917–35.917 | n/a |
| frame_start_to_submit mean | 8.501 | 8.501–8.501 | n/a |
| frame_start_to_submit p99 | 14.013 | 14.013–14.013 | n/a |
| submit_to_present mean | 13.692 | 13.692–13.692 | n/a |
| submit_to_present p99 | 30.433 | 30.433–30.433 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 16.974 | 24.703 | 30.177 | 31.618 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.10 | 1.10–1.10 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 4=18 5=12 6=17 7=11 8=14 9=28 10=37 11=24 12=30 13=34 | 0.0004 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 3 | 5.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 41943040 | 62914560.0 |
| bufferStagedPatches | 6.262 | 6.262–6.262 | 9 | 1871.0 |
| bufferStagedBytes | 16194088.089 | 16194088.089–16194088.089 | 36140776 | 4871111608.0 |
| bufferStagedGpuCopies | 9.582 | 9.582–9.582 | 14 | 2635.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 13.440 | 13.440–13.440 | 19 | 4017.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.947 | 3.947–3.947 | 4 | 1185.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 335.8 | 335.8–335.8 |
