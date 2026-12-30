| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 14.350 | 14.350–14.350 | n/a |
| frame p95 | 15.050 | 15.050–15.050 | n/a |
| frame p99 | 15.450 | 15.450–15.450 | n/a |
| steady frame avg | 14.330 | 14.330–14.330 | n/a |
| steady frame p95 | 15.050 | 15.050–15.050 | n/a |
| steady frame p99 | 15.300 | 15.300–15.300 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.047 | 0.047–0.047 | n/a |
| frame split RENDER | 1.023 | 1.023–1.023 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 13.283 | 13.283–13.283 | n/a |
| input_to_present mean | 30.543 | 30.543–30.543 | n/a |
| input_to_present p99 | 43.427 | 43.427–43.427 | n/a |
| cursor_to_present mean | 23.156 | 23.156–23.156 | n/a |
| cursor_to_present p99 | 24.526 | 24.526–24.526 | n/a |
| frame_start_to_submit mean | 6.451 | 6.451–6.451 | n/a |
| frame_start_to_submit p99 | 7.232 | 7.232–7.232 | n/a |
| submit_to_present mean | 22.111 | 22.111–22.111 | n/a |
| submit_to_present p99 | 23.569 | 23.569–23.569 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 14.328 | 15.046 | 15.301 | 15.490 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.90 | 0.90–0.90 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | not measured | not measured | 0.0822 |

Render device counters: unsupported by this backend.
