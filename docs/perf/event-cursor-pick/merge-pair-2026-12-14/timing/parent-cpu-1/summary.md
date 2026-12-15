| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 13.510 | 13.510–13.510 | n/a |
| frame p95 | 18.160 | 18.160–18.160 | n/a |
| frame p99 | 33.180 | 33.180–33.180 | n/a |
| steady frame avg | 12.730 | 12.730–12.730 | n/a |
| steady frame p95 | 16.410 | 16.410–16.410 | n/a |
| steady frame p99 | 18.840 | 18.840–18.840 | n/a |
| frame split INPUT | 0.002 | 0.002–0.002 | n/a |
| frame split UPDATE | 5.585 | 5.585–5.585 | n/a |
| frame split RENDER | 3.514 | 3.514–3.514 | n/a |
| frame split GPU | 3.160 | 3.160–3.160 | n/a |
| frame split Pacing | 0.380 | 0.380–0.380 | n/a |
| frame split Remainder | 0.872 | 0.872–0.872 | n/a |
| GPU frame commandBufferSpans | 3.160 | 3.160–3.160 | n/a |
| GPU frame envelope | 3.160 | 3.160–3.160 | n/a |
| input_to_present mean | 15.348 | 15.348–15.348 | n/a |
| input_to_present p99 | 21.731 | 21.731–21.731 | n/a |
| cursor_to_present mean | 6.899 | 6.899–6.899 | n/a |
| cursor_to_present p99 | 11.764 | 11.764–11.764 | n/a |
| frame_start_to_submit mean | 8.716 | 8.716–8.716 | n/a |
| frame_start_to_submit p99 | 11.123 | 11.123–11.123 | n/a |
| submit_to_present mean | 3.435 | 3.435–3.435 | n/a |
| submit_to_present p99 | 8.081 | 8.081–8.081 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 12.733 | 16.414 | 18.842 | 26.582 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.80 | 0.80–0.80 | 5 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | 0.0011 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 1 | 1.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 4194304 | 4194304.0 |
| bufferStagedPatches | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| bufferStagedBytes | 148.000 | 148.000–148.000 | 148 | 44400.0 |
| bufferFullReplacements | 15.000 | 15.000–15.000 | 18 | 4503.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 188.2 | 188.2–188.2 |
