| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 26.530 | 26.530–26.530 | n/a |
| frame p95 | 28.510 | 28.510–28.510 | n/a |
| frame p99 | 33.530 | 33.530–33.530 | n/a |
| steady frame avg | 25.460 | 25.460–25.460 | n/a |
| steady frame p95 | 28.510 | 28.510–28.510 | n/a |
| steady frame p99 | 28.790 | 28.790–28.790 | n/a |
| frame split INPUT | 0.003 | 0.003–0.003 | n/a |
| frame split UPDATE | 8.502 | 8.502–8.502 | n/a |
| frame split RENDER | 5.286 | 5.286–5.286 | n/a |
| frame split GPU | 11.230 | 11.230–11.230 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 1.508 | 1.508–1.508 | n/a |
| GPU frame commandBufferSpans | 11.230 | 11.230–11.230 | n/a |
| GPU frame envelope | 11.230 | 11.230–11.230 | n/a |
| input_to_present mean | 22.368 | 22.368–22.368 | n/a |
| input_to_present p99 | 22.950 | 22.950–22.950 | n/a |
| cursor_to_present mean | 16.906 | 16.906–16.906 | n/a |
| cursor_to_present p99 | 17.346 | 17.346–17.346 | n/a |
| frame_start_to_submit mean | 13.637 | 13.637–13.637 | n/a |
| frame_start_to_submit p99 | 17.001 | 17.001–17.001 | n/a |
| submit_to_present mean | 11.673 | 11.673–11.673 | n/a |
| submit_to_present p99 | 12.158 | 12.158–12.158 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 25.461 | 28.514 | 28.794 | 28.835 |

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
| bufferStagedBytes | 15996116.053 | 15996116.053–15996116.053 | 36140776 | 4819807624.0 |
| bufferFullReplacements | 13.000 | 13.000–13.000 | 13 | 3900.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 334.1 | 334.1–334.1 |
