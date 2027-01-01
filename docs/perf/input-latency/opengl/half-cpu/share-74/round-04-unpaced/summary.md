| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 14.380 | 14.380–14.380 | n/a |
| frame p95 | 15.010 | 15.010–15.010 | n/a |
| frame p99 | 15.490 | 15.490–15.490 | n/a |
| steady frame avg | 14.360 | 14.360–14.360 | n/a |
| steady frame p95 | 14.970 | 14.970–14.970 | n/a |
| steady frame p99 | 15.380 | 15.380–15.380 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.048 | 0.048–0.048 | n/a |
| frame split RENDER | 1.059 | 1.059–1.059 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 13.277 | 13.277–13.277 | n/a |
| input_to_present mean | 30.525 | 30.525–30.525 | n/a |
| input_to_present p99 | 43.746 | 43.746–43.746 | n/a |
| cursor_to_present mean | 23.205 | 23.205–23.205 | n/a |
| cursor_to_present p99 | 24.650 | 24.650–24.650 | n/a |
| frame_start_to_submit mean | 6.498 | 6.498–6.498 | n/a |
| frame_start_to_submit p99 | 7.146 | 7.146–7.146 | n/a |
| submit_to_present mean | 22.115 | 22.115–22.115 | n/a |
| submit_to_present p99 | 23.777 | 23.777–23.777 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 14.357 | 14.969 | 15.378 | 16.677 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.90 | 0.90–0.90 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | not measured | not measured | 0.1543 |

Render device counters: unsupported by this backend.
