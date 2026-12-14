| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 19.530 | 19.530–19.530 | n/a |
| frame p95 | 23.630 | 23.630–23.630 | n/a |
| frame p99 | 25.500 | 25.500–25.500 | n/a |
| steady frame avg | 19.240 | 19.240–19.240 | n/a |
| steady frame p95 | 22.320 | 22.320–22.320 | n/a |
| steady frame p99 | 24.240 | 24.240–24.240 | n/a |
| frame split INPUT | 0.007 | 0.007–0.007 | n/a |
| frame split UPDATE | 0.062 | 0.062–0.062 | n/a |
| frame split RENDER | 1.519 | 1.519–1.519 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 17.942 | 17.942–17.942 | n/a |
| input_to_present mean | 19.133 | 19.133–19.133 | n/a |
| input_to_present p99 | 24.137 | 24.137–24.137 | n/a |
| cursor_to_present mean | 19.041 | 19.041–19.041 | n/a |
| cursor_to_present p99 | 24.038 | 24.038–24.038 | n/a |
| frame_start_to_submit mean | 1.636 | 1.636–1.636 | n/a |
| frame_start_to_submit p99 | 3.036 | 3.036–3.036 | n/a |
| submit_to_present mean | 17.516 | 17.516–17.516 | n/a |
| submit_to_present p99 | 22.602 | 22.602–22.602 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 19.238 | 22.324 | 24.238 | 24.981 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.20 | 1.20–1.20 | 2 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 224 / 225 | 0 | 5.9332 |

Render device counters: unsupported by this backend.
