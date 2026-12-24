| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 16.610 | 16.610–16.610 | n/a |
| frame p95 | 17.770 | 17.770–17.770 | n/a |
| frame p99 | 18.400 | 18.400–18.400 | n/a |
| steady frame avg | 16.590 | 16.590–16.590 | n/a |
| steady frame p95 | 17.560 | 17.560–17.560 | n/a |
| steady frame p99 | 18.360 | 18.360–18.360 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.059 | 0.059–0.059 | n/a |
| frame split RENDER | 1.554 | 1.554–1.554 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 14.998 | 14.998–14.998 | n/a |
| input_to_present mean | 16.893 | 16.893–16.893 | n/a |
| input_to_present p99 | 32.704 | 32.704–32.704 | n/a |
| cursor_to_present mean | 16.363 | 16.363–16.363 | n/a |
| cursor_to_present p99 | 18.128 | 18.128–18.128 | n/a |
| frame_start_to_submit mean | 1.667 | 1.667–1.667 | n/a |
| frame_start_to_submit p99 | 2.256 | 2.256–2.256 | n/a |
| submit_to_present mean | 14.799 | 14.799–14.799 | n/a |
| submit_to_present p99 | 16.634 | 16.634–16.634 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 16.586 | 17.561 | 18.358 | 18.542 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.00 | 1.00–1.00 | 2 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | not measured | not measured | 0.106 |

Render device counters: unsupported by this backend.
