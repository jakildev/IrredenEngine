| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 286.700 | 286.700–286.700 | n/a |
| frame p95 | 307.110 | 307.110–307.110 | n/a |
| frame p99 | 331.980 | 331.980–331.980 | n/a |
| steady frame avg | 287.220 | 287.220–287.220 | n/a |
| steady frame p95 | 307.110 | 307.110–307.110 | n/a |
| steady frame p99 | 323.600 | 323.600–323.600 | n/a |
| frame split INPUT | 0.025 | 0.025–0.025 | n/a |
| frame split UPDATE | 276.663 | 276.663–276.663 | n/a |
| frame split RENDER | 8.910 | 8.910–8.910 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 1.099 | 1.099–1.099 | n/a |
| input_to_present mean | 59.619 | 59.619–59.619 | n/a |
| input_to_present p99 | 92.975 | 92.975–92.975 | n/a |
| cursor_to_present mean | 24.639 | 24.639–24.639 | n/a |
| cursor_to_present p99 | 54.839 | 54.839–54.839 | n/a |
| frame_start_to_submit mean | 287.199 | 287.199–287.199 | n/a |
| frame_start_to_submit p99 | 323.564 | 323.564–323.564 | n/a |
| submit_to_present mean | 15.895 | 15.895–15.895 | n/a |
| submit_to_present p99 | 46.025 | 46.025–46.025 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 287.219 | 307.110 | 323.596 | 337.149 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 8.00 | 8.00–8.00 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | 0.4403 |

Render device counters: unsupported by this backend.
