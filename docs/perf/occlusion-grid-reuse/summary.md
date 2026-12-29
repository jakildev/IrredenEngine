| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 14.370 | 14.370–14.370 | n/a |
| frame p95 | 15.040 | 15.040–15.040 | n/a |
| frame p99 | 15.340 | 15.340–15.340 | n/a |
| steady frame avg | 14.390 | 14.390–14.390 | n/a |
| steady frame p95 | 15.060 | 15.060–15.060 | n/a |
| steady frame p99 | 15.340 | 15.340–15.340 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.049 | 0.049–0.049 | n/a |
| frame split RENDER | 1.060 | 1.060–1.060 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 13.264 | 13.264–13.264 | n/a |
| input_to_present mean | 30.609 | 30.609–30.609 | n/a |
| input_to_present p99 | 43.946 | 43.946–43.946 | n/a |
| cursor_to_present mean | 28.604 | 28.604–28.604 | n/a |
| cursor_to_present p99 | 30.048 | 30.048–30.048 | n/a |
| frame_start_to_submit mean | 1.166 | 1.166–1.166 | n/a |
| frame_start_to_submit p99 | 2.318 | 2.318–2.318 | n/a |
| submit_to_present mean | 27.524 | 27.524–27.524 | n/a |
| submit_to_present p99 | 29.089 | 29.089–29.089 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 14.390 | 15.061 | 15.342 | 15.474 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.90 | 0.90–0.90 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | not measured | not measured | 0.0861 |

Render device counters: unsupported by this backend.
