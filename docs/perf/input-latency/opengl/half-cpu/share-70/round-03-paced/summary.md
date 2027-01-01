| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 16.590 | 16.590–16.590 | n/a |
| frame p95 | 17.600 | 17.600–17.600 | n/a |
| frame p99 | 18.330 | 18.330–18.330 | n/a |
| steady frame avg | 16.610 | 16.610–16.610 | n/a |
| steady frame p95 | 17.640 | 17.640–17.640 | n/a |
| steady frame p99 | 18.330 | 18.330–18.330 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.065 | 0.065–0.065 | n/a |
| frame split RENDER | 1.391 | 1.391–1.391 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 15.131 | 15.131–15.131 | n/a |
| input_to_present mean | 21.747 | 21.747–21.747 | n/a |
| input_to_present p99 | 36.439 | 36.439–36.439 | n/a |
| cursor_to_present mean | 16.013 | 16.013–16.013 | n/a |
| cursor_to_present p99 | 18.093 | 18.093–18.093 | n/a |
| frame_start_to_submit mean | 6.942 | 6.942–6.942 | n/a |
| frame_start_to_submit p99 | 8.211 | 8.211–8.211 | n/a |
| submit_to_present mean | 14.532 | 14.532–14.532 | n/a |
| submit_to_present p99 | 16.280 | 16.280–16.280 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 16.608 | 17.642 | 18.328 | 19.847 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.00 | 1.00–1.00 | 2 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | not measured | not measured | 0.0923 |

Render device counters: unsupported by this backend.
