| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 16.300 | 16.300–16.300 | n/a |
| frame p95 | 17.010 | 17.010–17.010 | n/a |
| frame p99 | 17.650 | 17.650–17.650 | n/a |
| steady frame avg | 16.390 | 16.390–16.390 | n/a |
| steady frame p95 | 17.030 | 17.030–17.030 | n/a |
| steady frame p99 | 17.500 | 17.500–17.500 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.060 | 0.060–0.060 | n/a |
| frame split RENDER | 1.292 | 1.292–1.292 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 14.948 | 14.948–14.948 | n/a |
| input_to_present mean | 21.416 | 21.416–21.416 | n/a |
| input_to_present p99 | 36.819 | 36.819–36.819 | n/a |
| cursor_to_present mean | 15.704 | 15.704–15.704 | n/a |
| cursor_to_present p99 | 16.952 | 16.952–16.952 | n/a |
| frame_start_to_submit mean | 6.727 | 6.727–6.727 | n/a |
| frame_start_to_submit p99 | 7.457 | 7.457–7.457 | n/a |
| submit_to_present mean | 14.413 | 14.413–14.413 | n/a |
| submit_to_present p99 | 15.828 | 15.828–15.828 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 16.393 | 17.033 | 17.498 | 19.160 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.00 | 1.00–1.00 | 2 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | not measured | not measured | 0.081 |

Render device counters: unsupported by this backend.
