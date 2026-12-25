| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 21.210 | 21.210–21.210 | n/a |
| frame p95 | 25.430 | 25.430–25.430 | n/a |
| frame p99 | 39.030 | 39.030–39.030 | n/a |
| steady frame avg | 20.060 | 20.060–20.060 | n/a |
| steady frame p95 | 25.410 | 25.410–25.410 | n/a |
| steady frame p99 | 27.050 | 27.050–27.050 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 6.865 | 6.865–6.865 | n/a |
| frame split RENDER | 5.078 | 5.078–5.078 | n/a |
| frame split GPU | 7.733 | 7.733–7.733 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 1.530 | 1.530–1.530 | n/a |
| GPU frame commandBufferSpans | 7.733 | 7.733–7.733 | n/a |
| GPU frame envelope | 7.733 | 7.733–7.733 | n/a |
| input_to_present mean | 18.722 | 18.722–18.722 | n/a |
| input_to_present p99 | 20.949 | 20.949–20.949 | n/a |
| cursor_to_present mean | 13.112 | 13.112–13.112 | n/a |
| cursor_to_present p99 | 14.958 | 14.958–14.958 | n/a |
| frame_start_to_submit mean | 11.740 | 11.740–11.740 | n/a |
| frame_start_to_submit p99 | 18.212 | 18.212–18.212 | n/a |
| submit_to_present mean | 8.196 | 8.196–8.196 | n/a |
| submit_to_present p99 | 10.036 | 10.036–10.036 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 20.061 | 25.413 | 27.052 | 28.071 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.20 | 1.20–1.20 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 45.000 (0.000) | 52390 / 0 (299) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | 0.00% (0-3) | 4=48 5=44 6=47 7=44 8=41 10=1 | 0.0025 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 3 | 5.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 41943040 | 62914560.0 |
| bufferStagedPatches | 44.000 | 44.000–44.000 | 47 | 13203.0 |
| bufferStagedBytes | 15070144.000 | 15070144.000–15070144.000 | 36141320 | 4542114376.0 |
| bufferStagedGpuCopies | 44.000 | 44.000–44.000 | 47 | 13203.0 |
| bufferStagedIndexBytes | 3763456.000 | 3763456.000–3763456.000 | 3763456 | 1125273344.0 |
| bufferFullReplacements | 28.000 | 28.000–28.000 | 28 | 8399.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 5.000 | 5.000–5.000 | 5 | 1500.0 |
| draws | 11.000 | 11.000–11.000 | 11 | 3300.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 757.2 | 757.2–757.2 |
