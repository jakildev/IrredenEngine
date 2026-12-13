| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 26.800 | 26.800–26.800 | n/a |
| frame p95 | 28.740 | 28.740–28.740 | n/a |
| frame p99 | 39.630 | 39.630–39.630 | n/a |
| steady frame avg | 25.610 | 25.610–25.610 | n/a |
| steady frame p95 | 28.610 | 28.610–28.610 | n/a |
| steady frame p99 | 28.820 | 28.820–28.820 | n/a |
| frame split INPUT | 0.003 | 0.003–0.003 | n/a |
| frame split UPDATE | 8.856 | 8.856–8.856 | n/a |
| frame split RENDER | 5.296 | 5.296–5.296 | n/a |
| frame split GPU | 11.148 | 11.148–11.148 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 1.495 | 1.495–1.495 | n/a |
| GPU frame commandBufferSpans | 11.148 | 11.148–11.148 | n/a |
| GPU frame envelope | 11.148 | 11.148–11.148 | n/a |
| input_to_present mean | 22.414 | 22.414–22.414 | n/a |
| input_to_present p99 | 23.072 | 23.072–23.072 | n/a |
| cursor_to_present mean | 16.816 | 16.816–16.816 | n/a |
| cursor_to_present p99 | 17.295 | 17.295–17.295 | n/a |
| frame_start_to_submit mean | 13.905 | 13.905–13.905 | n/a |
| frame_start_to_submit p99 | 17.094 | 17.094–17.094 | n/a |
| submit_to_present mean | 11.568 | 11.568–11.568 | n/a |
| submit_to_present p99 | 12.050 | 12.050–12.050 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 25.607 | 28.614 | 28.816 | 29.056 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.60 | 1.60–1.60 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | 0.0005 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 3 | 5.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 41943040 | 62914560.0 |
| bufferStagedPatches | 6.000 | 6.000–6.000 | 9 | 1803.0 |
| bufferStagedBytes | 15996097.849 | 15996097.849–15996097.849 | 36140776 | 4819774856.0 |
| bufferFullReplacements | 13.000 | 13.000–13.000 | 13 | 3900.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 334.1 | 334.1–334.1 |
