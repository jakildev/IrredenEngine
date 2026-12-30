| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 14.410 | 14.410–14.410 | n/a |
| frame p95 | 14.990 | 14.990–14.990 | n/a |
| frame p99 | 15.390 | 15.390–15.390 | n/a |
| steady frame avg | 14.410 | 14.410–14.410 | n/a |
| steady frame p95 | 14.980 | 14.980–14.980 | n/a |
| steady frame p99 | 15.390 | 15.390–15.390 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.047 | 0.047–0.047 | n/a |
| frame split RENDER | 1.029 | 1.029–1.029 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 13.338 | 13.338–13.338 | n/a |
| input_to_present mean | 30.640 | 30.640–30.640 | n/a |
| input_to_present p99 | 44.367 | 44.367–44.367 | n/a |
| cursor_to_present mean | 23.296 | 23.296–23.296 | n/a |
| cursor_to_present p99 | 24.828 | 24.828–24.828 | n/a |
| frame_start_to_submit mean | 6.469 | 6.469–6.469 | n/a |
| frame_start_to_submit p99 | 7.279 | 7.279–7.279 | n/a |
| submit_to_present mean | 22.243 | 22.243–22.243 | n/a |
| submit_to_present p99 | 23.706 | 23.706–23.706 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 14.405 | 14.982 | 15.389 | 15.821 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.90 | 0.90–0.90 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | not measured | not measured | 0.312 |

Render device counters: unsupported by this backend.
