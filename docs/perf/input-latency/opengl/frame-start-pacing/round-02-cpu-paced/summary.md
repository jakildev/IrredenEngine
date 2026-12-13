| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 285.340 | 285.340–285.340 | n/a |
| frame p95 | 307.470 | 307.470–307.470 | n/a |
| frame p99 | 323.440 | 323.440–323.440 | n/a |
| steady frame avg | 284.670 | 284.670–284.670 | n/a |
| steady frame p95 | 306.680 | 306.680–306.680 | n/a |
| steady frame p99 | 320.300 | 320.300–320.300 | n/a |
| frame split INPUT | 0.024 | 0.024–0.024 | n/a |
| frame split UPDATE | 275.287 | 275.287–275.287 | n/a |
| frame split RENDER | 8.907 | 8.907–8.907 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 1.126 | 1.126–1.126 | n/a |
| input_to_present mean | 60.240 | 60.240–60.240 | n/a |
| input_to_present p99 | 79.790 | 79.790–79.790 | n/a |
| cursor_to_present mean | 25.814 | 25.814–25.814 | n/a |
| cursor_to_present p99 | 45.967 | 45.967–45.967 | n/a |
| frame_start_to_submit mean | 284.526 | 284.526–284.526 | n/a |
| frame_start_to_submit p99 | 320.250 | 320.250–320.250 | n/a |
| submit_to_present mean | 17.144 | 17.144–17.144 | n/a |
| submit_to_present p99 | 37.872 | 37.872–37.872 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 284.666 | 306.682 | 320.296 | 323.439 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 8.00 | 8.00–8.00 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | 0.1114 |

Render device counters: unsupported by this backend.
