| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 26.640 | 26.640–26.640 | n/a |
| frame p95 | 28.550 | 28.550–28.550 | n/a |
| frame p99 | 33.730 | 33.730–33.730 | n/a |
| steady frame avg | 25.530 | 25.530–25.530 | n/a |
| steady frame p95 | 28.480 | 28.480–28.480 | n/a |
| steady frame p99 | 28.640 | 28.640–28.640 | n/a |
| frame split INPUT | 0.003 | 0.003–0.003 | n/a |
| frame split UPDATE | 8.667 | 8.667–8.667 | n/a |
| frame split RENDER | 5.285 | 5.285–5.285 | n/a |
| frame split GPU | 11.205 | 11.205–11.205 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 1.477 | 1.477–1.477 | n/a |
| GPU frame commandBufferSpans | 11.205 | 11.205–11.205 | n/a |
| GPU frame envelope | 11.205 | 11.205–11.205 | n/a |
| input_to_present mean | 22.375 | 22.375–22.375 | n/a |
| input_to_present p99 | 22.944 | 22.944–22.944 | n/a |
| cursor_to_present mean | 16.849 | 16.849–16.849 | n/a |
| cursor_to_present p99 | 17.374 | 17.374–17.374 | n/a |
| frame_start_to_submit mean | 13.766 | 13.766–13.766 | n/a |
| frame_start_to_submit p99 | 16.887 | 16.887–16.887 | n/a |
| submit_to_present mean | 11.618 | 11.618–11.618 | n/a |
| submit_to_present p99 | 12.123 | 12.123–12.123 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 25.534 | 28.480 | 28.643 | 28.886 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.60 | 1.60–1.60 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | 0.0006 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 3 | 5.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 41943040 | 62914560.0 |
| bufferStagedPatches | 6.000 | 6.000–6.000 | 9 | 1803.0 |
| bufferStagedBytes | 15996097.849 | 15996097.849–15996097.849 | 36140776 | 4819803528.0 |
| bufferFullReplacements | 13.000 | 13.000–13.000 | 13 | 3900.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 334.1 | 334.1–334.1 |
