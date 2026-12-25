| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 20.860 | 20.860–20.860 | n/a |
| frame p95 | 23.750 | 23.750–23.750 | n/a |
| frame p99 | 25.130 | 25.130–25.130 | n/a |
| steady frame avg | 20.270 | 20.270–20.270 | n/a |
| steady frame p95 | 23.620 | 23.620–23.620 | n/a |
| steady frame p99 | 25.060 | 25.060–25.060 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.032 | 0.032–0.032 | n/a |
| frame split RENDER | 2.063 | 2.063–2.063 | n/a |
| frame split GPU | 19.934 | 19.934–19.934 | n/a |
| frame split Pacing | 0.115 | 0.115–0.115 | n/a |
| frame split Remainder | -1.280 | -1.280–-1.280 | n/a |
| GPU frame commandBufferSpans | 19.934 | 19.934–19.934 | n/a |
| GPU frame envelope | 19.934 | 19.934–19.934 | n/a |
| GPU exclusive stage sum | 22.526 | 22.526–22.526 | n/a |
| GPU bakeSunShadowMap | 2.221 | 2.221–2.221 | n/a |
| GPU buildLightOcclusionGrid | 0.019 | 0.019–0.019 | n/a |
| GPU canvasClear | 0.128 | 0.128–0.128 | n/a |
| GPU computeLightVolume | 0.414 | 0.414–0.414 | n/a |
| GPU computeSunShadow | 0.032 | 0.032–0.032 | n/a |
| GPU computeVoxelAO | 0.014 | 0.014–0.014 | n/a |
| GPU computeVoxelAoPerAxis | 0.349 | 0.349–0.349 | n/a |
| GPU fbToScreen | 0.028 | 0.028–0.028 | n/a |
| GPU fogToTrixel | 0.011 | 0.011–0.011 | n/a |
| GPU guiToScreen | 0.093 | 0.093–0.093 | n/a |
| GPU lightingOverflow | 0.032 | 0.032–0.032 | n/a |
| GPU lightingToTrixel | 0.013 | 0.013–0.013 | n/a |
| GPU perAxisCellCompact | 0.094 | 0.094–0.094 | n/a |
| GPU perAxisSurfaceFb | 11.450 | 11.450–11.450 | n/a |
| GPU textToTrixel | 0.126 | 0.126–0.126 | n/a |
| GPU trixelToFb | 2.241 | 2.241–2.241 | n/a |
| GPU voxelCompact | 0.185 | 0.185–0.185 | n/a |
| GPU voxelPerAxisFinalize | 0.202 | 0.202–0.202 | n/a |
| GPU voxelPerAxisOverflow | 0.657 | 0.657–0.657 | n/a |
| GPU voxelPerAxisStore | 0.160 | 0.160–0.160 | n/a |
| GPU voxelSunFaces | 4.057 | 4.057–4.057 | n/a |
| input_to_present mean | 23.996 | 23.996–23.996 | n/a |
| input_to_present p99 | 42.119 | 42.119–42.119 | n/a |
| cursor_to_present mean | 23.685 | 23.685–23.685 | n/a |
| cursor_to_present p99 | 30.053 | 30.053–30.053 | n/a |
| frame_start_to_submit mean | 3.660 | 3.660–3.660 | n/a |
| frame_start_to_submit p99 | 10.836 | 10.836–10.836 | n/a |
| submit_to_present mean | 20.124 | 20.124–20.124 | n/a |
| submit_to_present p99 | 24.922 | 24.922–24.922 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 15 of each run excluded | 45 | 20.273 | 23.621 | 25.060 | 25.060 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.30 | 1.30–1.30 | 2 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 60 / 60 | 0 | 60 | 45.000 (0.000) | 5135 / 0 (60) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 45 / 45 | 1 | 0.00% (0-3) | 4=10 5=4 6=2 7=1 8=6 9=3 10=8 11=3 12=1 13=7 | 0.0004 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 45.044 | 45.044–45.044 | 46 | 2672.0 |
| bufferStagedBytes | 1471454.400 | 1471454.400–1471454.400 | 2129116 | 66460248.0 |
| bufferStagedGpuCopies | 45.044 | 45.044–45.044 | 46 | 2672.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 32.444 | 32.444–32.444 | 35 | 1880.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 5.667 | 5.667–5.667 | 6 | 345.0 |
| draws | 11.000 | 11.000–11.000 | 11 | 660.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 942.9 | 942.9–942.9 |
