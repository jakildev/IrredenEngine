| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 19.130 | 19.130–19.130 | n/a |
| frame p95 | 21.950 | 21.950–21.950 | n/a |
| frame p99 | 23.050 | 23.050–23.050 | n/a |
| steady frame avg | 19.290 | 19.290–19.290 | n/a |
| steady frame p95 | 22.010 | 22.010–22.010 | n/a |
| steady frame p99 | 23.050 | 23.050–23.050 | n/a |
| frame split INPUT | 0.007 | 0.007–0.007 | n/a |
| frame split UPDATE | 0.066 | 0.066–0.066 | n/a |
| frame split RENDER | 1.360 | 1.360–1.360 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 17.699 | 17.699–17.699 | n/a |
| input_to_present mean | 19.925 | 19.925–19.925 | n/a |
| input_to_present p99 | 24.228 | 24.228–24.228 | n/a |
| cursor_to_present mean | 19.831 | 19.831–19.831 | n/a |
| cursor_to_present p99 | 24.146 | 24.146–24.146 | n/a |
| frame_start_to_submit mean | 3.381 | 3.381–3.381 | n/a |
| frame_start_to_submit p99 | 5.011 | 5.011–5.011 | n/a |
| submit_to_present mean | 18.514 | 18.514–18.514 | n/a |
| submit_to_present p99 | 23.039 | 23.039–23.039 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 19.290 | 22.007 | 23.050 | 23.394 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.10 | 1.10–1.10 | 2 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 223 / 225 | 1 | 0.1058 |

Render device counters: unsupported by this backend.
