| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 28.880 | 28.880–28.880 | n/a |
| frame p95 | 31.130 | 31.130–31.130 | n/a |
| frame p99 | 63.050 | 63.050–63.050 | n/a |
| steady frame avg | 26.930 | 26.930–26.930 | n/a |
| steady frame p95 | 30.870 | 30.870–30.870 | n/a |
| steady frame p99 | 31.710 | 31.710–31.710 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 9.695 | 9.695–9.695 | n/a |
| frame split RENDER | 5.822 | 5.822–5.822 | n/a |
| frame split GPU | 11.326 | 11.326–11.326 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 2.039 | 2.039–2.039 | n/a |
| GPU frame commandBufferSpans | 11.326 | 11.326–11.326 | n/a |
| GPU frame envelope | 11.326 | 11.326–11.326 | n/a |
| GPU exclusive stage sum | 31.053 | 31.053–31.053 | n/a |
| GPU bakeSunShadowMap | 0.120 | 0.120–0.120 | n/a |
| GPU canvasClear | 0.130 | 0.130–0.130 | n/a |
| GPU cardinalSurfaceFb | 11.013 | 11.013–11.013 | n/a |
| GPU computeLightVolume | 0.282 | 0.282–0.282 | n/a |
| GPU computeSunShadow | 0.032 | 0.032–0.032 | n/a |
| GPU computeVoxelAO | 0.052 | 0.052–0.052 | n/a |
| GPU fbToScreen | 0.032 | 0.032–0.032 | n/a |
| GPU fogToTrixel | 0.012 | 0.012–0.012 | n/a |
| GPU guiToScreen | 0.095 | 0.095–0.095 | n/a |
| GPU lightingToTrixel | 0.035 | 0.035–0.035 | n/a |
| GPU textToTrixel | 0.128 | 0.128–0.128 | n/a |
| GPU trixelToFb | 9.069 | 9.069–9.069 | n/a |
| GPU voxelCardinalElect | 0.570 | 0.570–0.570 | n/a |
| GPU voxelCardinalOcclusion | 1.160 | 1.160–1.160 | n/a |
| GPU voxelCompact | 0.190 | 0.190–0.190 | n/a |
| GPU voxelStage1 | 4.430 | 4.430–4.430 | n/a |
| GPU voxelStage2 | 0.531 | 0.531–0.531 | n/a |
| GPU voxelSunFaces | 3.172 | 3.172–3.172 | n/a |
| input_to_present mean | 23.155 | 23.155–23.155 | n/a |
| input_to_present p99 | 24.586 | 24.586–24.586 | n/a |
| cursor_to_present mean | 17.492 | 17.492–17.492 | n/a |
| cursor_to_present p99 | 18.289 | 18.289–18.289 | n/a |
| frame_start_to_submit mean | 15.064 | 15.064–15.064 | n/a |
| frame_start_to_submit p99 | 19.877 | 19.877–19.877 | n/a |
| submit_to_present mean | 11.733 | 11.733–11.733 | n/a |
| submit_to_present p99 | 12.384 | 12.384–12.384 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 26.927 | 30.872 | 31.708 | 32.636 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.70 | 1.70–1.70 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | 0.00% (0-3) | 4=52 5=36 6=34 7=45 8=57 9=1 | 0.0004 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 3 | 5.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 41943040 | 62914560.0 |
| bufferStagedPatches | 6.000 | 6.000–6.000 | 9 | 1803.0 |
| bufferStagedBytes | 15997117.440 | 15997117.440–15997117.440 | 36140776 | 4819852712.0 |
| bufferStagedGpuCopies | 9.493 | 9.493–9.493 | 12 | 2684.0 |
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
