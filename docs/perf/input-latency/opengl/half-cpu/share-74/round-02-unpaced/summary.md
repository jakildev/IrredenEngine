| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 14.460 | 14.460–14.460 | n/a |
| frame p95 | 15.140 | 15.140–15.140 | n/a |
| frame p99 | 15.590 | 15.590–15.590 | n/a |
| steady frame avg | 14.460 | 14.460–14.460 | n/a |
| steady frame p95 | 15.050 | 15.050–15.050 | n/a |
| steady frame p99 | 15.460 | 15.460–15.460 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.049 | 0.049–0.049 | n/a |
| frame split RENDER | 1.046 | 1.046–1.046 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 13.364 | 13.364–13.364 | n/a |
| input_to_present mean | 30.688 | 30.688–30.688 | n/a |
| input_to_present p99 | 44.303 | 44.303–44.303 | n/a |
| cursor_to_present mean | 23.403 | 23.403–23.403 | n/a |
| cursor_to_present p99 | 25.083 | 25.083–25.083 | n/a |
| frame_start_to_submit mean | 6.472 | 6.472–6.472 | n/a |
| frame_start_to_submit p99 | 7.423 | 7.423–7.423 | n/a |
| submit_to_present mean | 22.340 | 22.340–22.340 | n/a |
| submit_to_present p99 | 24.065 | 24.065–24.065 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 14.457 | 15.047 | 15.457 | 15.929 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.90 | 0.90–0.90 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | not measured | not measured | 0.4215 |

Render device counters: unsupported by this backend.
