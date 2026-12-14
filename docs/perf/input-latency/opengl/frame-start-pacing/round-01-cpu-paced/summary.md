| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 287.120 | 287.120–287.120 | n/a |
| frame p95 | 307.020 | 307.020–307.020 | n/a |
| frame p99 | 323.820 | 323.820–323.820 | n/a |
| steady frame avg | 285.980 | 285.980–285.980 | n/a |
| steady frame p95 | 304.790 | 304.790–304.790 | n/a |
| steady frame p99 | 313.490 | 313.490–313.490 | n/a |
| frame split INPUT | 0.024 | 0.024–0.024 | n/a |
| frame split UPDATE | 276.897 | 276.897–276.897 | n/a |
| frame split RENDER | 9.090 | 9.090–9.090 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 1.111 | 1.111–1.111 | n/a |
| input_to_present mean | 59.169 | 59.169–59.169 | n/a |
| input_to_present p99 | 83.992 | 83.992–83.992 | n/a |
| cursor_to_present mean | 24.512 | 24.512–24.512 | n/a |
| cursor_to_present p99 | 47.658 | 47.658–47.658 | n/a |
| frame_start_to_submit mean | 285.954 | 285.954–285.954 | n/a |
| frame_start_to_submit p99 | 313.442 | 313.442–313.442 | n/a |
| submit_to_present mean | 15.623 | 15.623–15.623 | n/a |
| submit_to_present p99 | 39.381 | 39.381–39.381 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 285.980 | 304.791 | 313.492 | 323.822 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 8.00 | 8.00–8.00 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | 0.2177 |

Render device counters: unsupported by this backend.
