| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 19.500 | 19.500–19.500 | n/a |
| frame p95 | 23.300 | 23.300–23.300 | n/a |
| frame p99 | 24.110 | 24.110–24.110 | n/a |
| steady frame avg | 19.670 | 19.670–19.670 | n/a |
| steady frame p95 | 23.460 | 23.460–23.460 | n/a |
| steady frame p99 | 24.110 | 24.110–24.110 | n/a |
| frame split INPUT | 0.006 | 0.006–0.006 | n/a |
| frame split UPDATE | 0.061 | 0.061–0.061 | n/a |
| frame split RENDER | 1.502 | 1.502–1.502 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 17.928 | 17.928–17.928 | n/a |
| input_to_present mean | 19.558 | 19.558–19.558 | n/a |
| input_to_present p99 | 23.970 | 23.970–23.970 | n/a |
| cursor_to_present mean | 19.470 | 19.470–19.470 | n/a |
| cursor_to_present p99 | 23.843 | 23.843–23.843 | n/a |
| frame_start_to_submit mean | 1.626 | 1.626–1.626 | n/a |
| frame_start_to_submit p99 | 2.589 | 2.589–2.589 | n/a |
| submit_to_present mean | 17.953 | 17.953–17.953 | n/a |
| submit_to_present p99 | 22.384 | 22.384–22.384 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 19.671 | 23.459 | 24.115 | 26.166 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.20 | 1.20–1.20 | 2 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 224 / 225 | 0 | 0.0832 |

Render device counters: unsupported by this backend.
