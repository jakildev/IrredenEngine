| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 9.110 | 9.110–9.110 | n/a |
| frame p95 | 10.310 | 10.310–10.310 | n/a |
| frame p99 | 10.470 | 10.470–10.470 | n/a |
| steady frame avg | 8.900 | 8.900–8.900 | n/a |
| steady frame p95 | 10.240 | 10.240–10.240 | n/a |
| steady frame p99 | 10.470 | 10.470–10.470 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.019 | 0.019–0.019 | n/a |
| frame split RENDER | 2.262 | 2.262–2.262 | n/a |
| frame split GPU | 6.596 | 6.596–6.596 | n/a |
| frame split Pacing | 2.977 | 2.977–2.977 | n/a |
| frame split Remainder | -2.741 | -2.741–-2.741 | n/a |
| GPU frame commandBufferSpans | 6.596 | 6.596–6.596 | n/a |
| GPU frame envelope | 6.596 | 6.596–6.596 | n/a |
| GPU exclusive stage sum | 6.786 | 6.786–6.786 | n/a |
| GPU bakeSunShadowMap | 0.128 | 0.128–0.128 | n/a |
| GPU buildLightOcclusionGrid | 0.017 | 0.017–0.017 | n/a |
| GPU canvasClear | 0.158 | 0.158–0.158 | n/a |
| GPU computeLightVolume | 0.321 | 0.321–0.321 | n/a |
| GPU computeSunShadow | 0.034 | 0.034–0.034 | n/a |
| GPU computeVoxelAO | 0.019 | 0.019–0.019 | n/a |
| GPU computeVoxelAoPerAxis | 0.044 | 0.044–0.044 | n/a |
| GPU fbToScreen | 0.035 | 0.035–0.035 | n/a |
| GPU fogToTrixel | 0.012 | 0.012–0.012 | n/a |
| GPU guiToScreen | 0.117 | 0.117–0.117 | n/a |
| GPU lightingOverflow | 0.035 | 0.035–0.035 | n/a |
| GPU lightingToTrixel | 0.016 | 0.016–0.016 | n/a |
| GPU perAxisCellCompact | 0.082 | 0.082–0.082 | n/a |
| GPU perAxisSurfaceFb | 0.292 | 0.292–0.292 | n/a |
| GPU textToTrixel | 0.121 | 0.121–0.121 | n/a |
| GPU trixelToFb | 0.271 | 0.271–0.271 | n/a |
| GPU voxelCompact | 0.218 | 0.218–0.218 | n/a |
| GPU voxelPerAxisFinalize | 0.208 | 0.208–0.208 | n/a |
| GPU voxelPerAxisOverflow | 0.766 | 0.766–0.766 | n/a |
| GPU voxelPerAxisStore | 0.178 | 0.178–0.178 | n/a |
| GPU voxelSunFaces | 3.714 | 3.714–3.714 | n/a |
| input_to_present mean | 13.318 | 13.318–13.318 | n/a |
| input_to_present p99 | 20.555 | 20.555–20.555 | n/a |
| cursor_to_present mean | 9.175 | 9.175–9.175 | n/a |
| cursor_to_present p99 | 10.366 | 10.366–10.366 | n/a |
| frame_start_to_submit mean | 2.348 | 2.348–2.348 | n/a |
| frame_start_to_submit p99 | 2.529 | 2.529–2.529 | n/a |
| submit_to_present mean | 6.886 | 6.886–6.886 | n/a |
| submit_to_present p99 | 7.967 | 7.967–7.967 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 15 of each run excluded | 45 | 8.897 | 10.238 | 10.471 | 10.471 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.60 | 0.60–0.60 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 60 / 60 | 0 | 60 | 45.000 (0.000) | 5135 / 0 (60) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 45 / 45 | 1 | 0.00% (0-3) | 4=14 5=5 6=10 7=2 8=7 9=1 10=1 12=2 13=3 | 0.0003 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 43.089 | 43.089–43.089 | 45 | 2584.0 |
| bufferStagedBytes | 109527.467 | 109527.467–109527.467 | 2113488 | 5173536.0 |
| bufferStagedGpuCopies | 43.089 | 43.089–43.089 | 45 | 2584.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 28.000 | 28.000–28.000 | 28 | 1680.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 6.000 | 6.000–6.000 | 6 | 360.0 |
| draws | 11.000 | 11.000–11.000 | 11 | 660.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 741.4 | 741.4–741.4 |
