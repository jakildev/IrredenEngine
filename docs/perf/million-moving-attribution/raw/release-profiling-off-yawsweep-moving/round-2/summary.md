| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 21.550 | 21.550–21.550 | n/a |
| frame p95 | 25.620 | 25.620–25.620 | n/a |
| frame p99 | 46.050 | 46.050–46.050 | n/a |
| steady frame avg | 20.440 | 20.440–20.440 | n/a |
| steady frame p95 | 25.570 | 25.570–25.570 | n/a |
| steady frame p99 | 28.740 | 28.740–28.740 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 6.326 | 6.326–6.326 | n/a |
| frame split RENDER | 5.015 | 5.015–5.015 | n/a |
| frame split GPU | 8.652 | 8.652–8.652 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 1.556 | 1.556–1.556 | n/a |
| GPU frame commandBufferSpans | 8.652 | 8.652–8.652 | n/a |
| GPU frame envelope | 8.652 | 8.652–8.652 | n/a |
| input_to_present mean | 19.109 | 19.109–19.109 | n/a |
| input_to_present p99 | 23.359 | 23.359–23.359 | n/a |
| cursor_to_present mean | 14.124 | 14.124–14.124 | n/a |
| cursor_to_present p99 | 16.762 | 16.762–16.762 | n/a |
| frame_start_to_submit mean | 11.000 | 11.000–11.000 | n/a |
| frame_start_to_submit p99 | 17.566 | 17.566–17.566 | n/a |
| submit_to_present mean | 9.319 | 9.319–9.319 | n/a |
| submit_to_present p99 | 11.538 | 11.538–11.538 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 20.444 | 25.575 | 28.744 | 36.297 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.30 | 1.30–1.30 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (358.800) | 85027 / 0 (295) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | 0.00% (0-3) | 4=45 5=45 6=51 7=34 8=49 12=1 | 0.0005 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 3 | 6.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 41943040 | 67108864.0 |
| bufferStagedPatches | 43.493 | 43.493–43.493 | 44 | 13051.0 |
| bufferStagedBytes | 15923442.773 | 15923442.773–15923442.773 | 36140776 | 4781955528.0 |
| bufferStagedGpuCopies | 44.667 | 44.667–44.667 | 59 | 13582.0 |
| bufferStagedIndexBytes | 444352.284 | 444352.284–444352.284 | 3916032 | 211467520.0 |
| bufferFullReplacements | 27.787 | 27.787–27.787 | 28 | 8336.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 4.973 | 4.973–4.973 | 5 | 1492.0 |
| draws | 10.907 | 10.907–10.907 | 11 | 3272.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 766.6 | 766.6–766.6 |
