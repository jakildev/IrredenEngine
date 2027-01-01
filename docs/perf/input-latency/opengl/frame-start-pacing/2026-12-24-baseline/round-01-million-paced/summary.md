| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 16.360 | 16.360–16.360 | n/a |
| frame p95 | 16.820 | 16.820–16.820 | n/a |
| frame p99 | 17.320 | 17.320–17.320 | n/a |
| steady frame avg | 16.360 | 16.360–16.360 | n/a |
| steady frame p95 | 16.820 | 16.820–16.820 | n/a |
| steady frame p99 | 17.250 | 17.250–17.250 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.051 | 0.051–0.051 | n/a |
| frame split RENDER | 1.375 | 1.375–1.375 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 14.938 | 14.938–14.938 | n/a |
| input_to_present mean | 16.818 | 16.818–16.818 | n/a |
| input_to_present p99 | 31.997 | 31.997–31.997 | n/a |
| cursor_to_present mean | 16.455 | 16.455–16.455 | n/a |
| cursor_to_present p99 | 18.082 | 18.082–18.082 | n/a |
| frame_start_to_submit mean | 1.867 | 1.867–1.867 | n/a |
| frame_start_to_submit p99 | 2.667 | 2.667–2.667 | n/a |
| submit_to_present mean | 15.089 | 15.089–15.089 | n/a |
| submit_to_present p99 | 16.775 | 16.775–16.775 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 16.361 | 16.821 | 17.254 | 18.445 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.00 | 1.00–1.00 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | not measured | not measured | 0.1137 |

Render device counters: unsupported by this backend.
