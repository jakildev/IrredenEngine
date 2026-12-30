| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 18.400 | 18.400–18.400 | n/a |
| frame p95 | 25.660 | 25.660–25.660 | n/a |
| frame p99 | 33.870 | 33.870–33.870 | n/a |
| steady frame avg | 16.110 | 16.110–16.110 | n/a |
| steady frame p95 | 16.540 | 16.540–16.540 | n/a |
| steady frame p99 | 16.650 | 16.650–16.650 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 4.822 | 4.822–4.822 | n/a |
| frame split RENDER | 5.395 | 5.395–5.395 | n/a |
| frame split GPU | 11.303 | 11.303–11.303 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -3.125 | -3.125–-3.125 | n/a |
| GPU frame commandBufferSpans | 11.303 | 11.303–11.303 | n/a |
| GPU frame envelope | 11.303 | 11.303–11.303 | n/a |
| GPU exclusive stage sum | 31.145 | 31.145–31.145 | n/a |
| GPU bakeSunShadowMap | 0.130 | 0.130–0.130 | n/a |
| GPU buildLightOcclusionGrid | 0.020 | 0.020–0.020 | n/a |
| GPU canvasClear | 0.134 | 0.134–0.134 | n/a |
| GPU cardinalSurfaceFb | 11.058 | 11.058–11.058 | n/a |
| GPU computeLightVolume | 0.293 | 0.293–0.293 | n/a |
| GPU computeSunShadow | 0.037 | 0.037–0.037 | n/a |
| GPU computeVoxelAO | 0.053 | 0.053–0.053 | n/a |
| GPU fbToScreen | 0.034 | 0.034–0.034 | n/a |
| GPU fogToTrixel | 0.014 | 0.014–0.014 | n/a |
| GPU guiToScreen | 0.095 | 0.095–0.095 | n/a |
| GPU lightingToTrixel | 0.037 | 0.037–0.037 | n/a |
| GPU textToTrixel | 0.131 | 0.131–0.131 | n/a |
| GPU trixelToFb | 9.057 | 9.057–9.057 | n/a |
| GPU voxelCardinalElect | 0.582 | 0.582–0.582 | n/a |
| GPU voxelCardinalOcclusion | 1.175 | 1.175–1.175 | n/a |
| GPU voxelCompact | 0.185 | 0.185–0.185 | n/a |
| GPU voxelStage1 | 4.409 | 4.409–4.409 | n/a |
| GPU voxelStage2 | 0.539 | 0.539–0.539 | n/a |
| GPU voxelSunFaces | 3.162 | 3.162–3.162 | n/a |
| input_to_present mean | 21.920 | 21.920–21.920 | n/a |
| input_to_present p99 | 32.989 | 32.989–32.989 | n/a |
| cursor_to_present mean | 17.089 | 17.089–17.089 | n/a |
| cursor_to_present p99 | 17.606 | 17.606–17.606 | n/a |
| frame_start_to_submit mean | 9.726 | 9.726–9.726 | n/a |
| frame_start_to_submit p99 | 10.306 | 10.306–10.306 | n/a |
| submit_to_present mean | 11.724 | 11.724–11.724 | n/a |
| submit_to_present p99 | 12.167 | 12.167–12.167 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 16.108 | 16.538 | 16.648 | 16.690 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.10 | 1.10–1.10 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 4=21 5=28 6=27 7=21 8=21 9=21 10=21 11=19 12=17 13=29 | 0.0005 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 3 | 5.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 41943040 | 62914560.0 |
| bufferStagedPatches | 6.093 | 6.093–6.093 | 9 | 1829.0 |
| bufferStagedBytes | 16064668.889 | 16064668.889–16064668.889 | 36140776 | 4839597624.0 |
| bufferStagedGpuCopies | 9.204 | 9.204–9.204 | 14 | 2574.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 13.187 | 13.187–13.187 | 19 | 3948.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.969 | 3.969–3.969 | 4 | 1192.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 335.8 | 335.8–335.8 |
