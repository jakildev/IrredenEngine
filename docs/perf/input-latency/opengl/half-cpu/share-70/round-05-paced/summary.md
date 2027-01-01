| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 16.600 | 16.600–16.600 | n/a |
| frame p95 | 17.650 | 17.650–17.650 | n/a |
| frame p99 | 18.260 | 18.260–18.260 | n/a |
| steady frame avg | 16.500 | 16.500–16.500 | n/a |
| steady frame p95 | 17.650 | 17.650–17.650 | n/a |
| steady frame p99 | 18.260 | 18.260–18.260 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.070 | 0.070–0.070 | n/a |
| frame split RENDER | 1.501 | 1.501–1.501 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 15.030 | 15.030–15.030 | n/a |
| input_to_present mean | 21.727 | 21.727–21.727 | n/a |
| input_to_present p99 | 36.108 | 36.108–36.108 | n/a |
| cursor_to_present mean | 15.973 | 15.973–15.973 | n/a |
| cursor_to_present p99 | 18.113 | 18.113–18.113 | n/a |
| frame_start_to_submit mean | 7.053 | 7.053–7.053 | n/a |
| frame_start_to_submit p99 | 8.431 | 8.431–8.431 | n/a |
| submit_to_present mean | 14.402 | 14.402–14.402 | n/a |
| submit_to_present p99 | 16.287 | 16.287–16.287 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 16.501 | 17.655 | 18.257 | 18.422 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.00 | 1.00–1.00 | 2 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | not measured | not measured | 0.7831 |

Render device counters: unsupported by this backend.
