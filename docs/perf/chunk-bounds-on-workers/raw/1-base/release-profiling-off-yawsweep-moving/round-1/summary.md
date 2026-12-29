| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 21.380 | 21.380–21.380 | n/a |
| frame p95 | 24.180 | 24.180–24.180 | n/a |
| frame p99 | 34.030 | 34.030–34.030 | n/a |
| steady frame avg | 20.490 | 20.490–20.490 | n/a |
| steady frame p95 | 24.180 | 24.180–24.180 | n/a |
| steady frame p99 | 24.990 | 24.990–24.990 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 4.868 | 4.868–4.868 | n/a |
| frame split RENDER | 6.341 | 6.341–6.341 | n/a |
| frame split GPU | 8.710 | 8.710–8.710 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 1.466 | 1.466–1.466 | n/a |
| GPU frame commandBufferSpans | 8.710 | 8.710–8.710 | n/a |
| GPU frame envelope | 8.710 | 8.710–8.710 | n/a |
| input_to_present mean | 19.421 | 19.421–19.421 | n/a |
| input_to_present p99 | 22.019 | 22.019–22.019 | n/a |
| cursor_to_present mean | 15.543 | 15.543–15.543 | n/a |
| cursor_to_present p99 | 18.187 | 18.187–18.187 | n/a |
| frame_start_to_submit mean | 10.954 | 10.954–10.954 | n/a |
| frame_start_to_submit p99 | 14.482 | 14.482–14.482 | n/a |
| submit_to_present mean | 9.382 | 9.382–9.382 | n/a |
| submit_to_present p99 | 12.245 | 12.245–12.245 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 20.494 | 24.184 | 24.989 | 25.372 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.30 | 1.30–1.30 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (358.800) | 87732 / 0 (295) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | 0.00% (0-3) | 4=15 5=5 6=27 7=40 8=24 9=26 10=22 11=27 12=24 13=15 | 0.0004 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 3 | 6.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 41943040 | 67108864.0 |
| bufferStagedPatches | 43.493 | 43.493–43.493 | 44 | 13051.0 |
| bufferStagedBytes | 15923424.569 | 15923424.569–15923424.569 | 36140776 | 4781943240.0 |
| bufferStagedGpuCopies | 44.667 | 44.667–44.667 | 59 | 13582.0 |
| bufferStagedIndexBytes | 444347.733 | 444347.733–444347.733 | 3916032 | 211466496.0 |
| bufferFullReplacements | 27.787 | 27.787–27.787 | 28 | 8336.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 4.973 | 4.973–4.973 | 5 | 1492.0 |
| draws | 10.907 | 10.907–10.907 | 11 | 3272.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 766.6 | 766.6–766.6 |
