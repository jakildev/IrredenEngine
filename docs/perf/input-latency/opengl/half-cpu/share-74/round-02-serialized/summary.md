| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 20.210 | 20.210–20.210 | n/a |
| frame p95 | 20.830 | 20.830–20.830 | n/a |
| frame p99 | 21.360 | 21.360–21.360 | n/a |
| steady frame avg | 20.200 | 20.200–20.200 | n/a |
| steady frame p95 | 20.830 | 20.830–20.830 | n/a |
| steady frame p99 | 21.360 | 21.360–21.360 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.068 | 0.068–0.068 | n/a |
| frame split RENDER | 1.210 | 1.210–1.210 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 18.934 | 18.934–18.934 | n/a |
| input_to_present mean | 20.057 | 20.057–20.057 | n/a |
| input_to_present p99 | 21.216 | 21.216–21.216 | n/a |
| cursor_to_present mean | 14.672 | 14.672–14.672 | n/a |
| cursor_to_present p99 | 15.814 | 15.814–15.814 | n/a |
| frame_start_to_submit mean | 6.608 | 6.608–6.608 | n/a |
| frame_start_to_submit p99 | 7.545 | 7.545–7.545 | n/a |
| submit_to_present mean | 13.477 | 13.477–13.477 | n/a |
| submit_to_present p99 | 14.362 | 14.362–14.362 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 20.205 | 20.830 | 21.365 | 21.426 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.20 | 1.20–1.20 | 2 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | not measured | not measured | 0.1092 |

Render device counters: unsupported by this backend.
