| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 14.430 | 14.430–14.430 | n/a |
| frame p95 | 15.070 | 15.070–15.070 | n/a |
| frame p99 | 15.760 | 15.760–15.760 | n/a |
| steady frame avg | 14.450 | 14.450–14.450 | n/a |
| steady frame p95 | 15.060 | 15.060–15.060 | n/a |
| steady frame p99 | 15.630 | 15.630–15.630 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.049 | 0.049–0.049 | n/a |
| frame split RENDER | 1.063 | 1.063–1.063 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 13.323 | 13.323–13.323 | n/a |
| input_to_present mean | 30.667 | 30.667–30.667 | n/a |
| input_to_present p99 | 44.558 | 44.558–44.558 | n/a |
| cursor_to_present mean | 23.385 | 23.385–23.385 | n/a |
| cursor_to_present p99 | 25.179 | 25.179–25.179 | n/a |
| frame_start_to_submit mean | 6.475 | 6.475–6.475 | n/a |
| frame_start_to_submit p99 | 7.456 | 7.456–7.456 | n/a |
| submit_to_present mean | 22.326 | 22.326–22.326 | n/a |
| submit_to_present p99 | 24.229 | 24.229–24.229 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 14.447 | 15.057 | 15.627 | 15.834 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.90 | 0.90–0.90 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | not measured | not measured | 0.0877 |

Render device counters: unsupported by this backend.
