| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 16.500 | 16.500–16.500 | n/a |
| frame p95 | 17.360 | 17.360–17.360 | n/a |
| frame p99 | 18.250 | 18.250–18.250 | n/a |
| steady frame avg | 16.500 | 16.500–16.500 | n/a |
| steady frame p95 | 17.340 | 17.340–17.340 | n/a |
| steady frame p99 | 18.120 | 18.120–18.120 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.053 | 0.053–0.053 | n/a |
| frame split RENDER | 1.414 | 1.414–1.414 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 15.035 | 15.035–15.035 | n/a |
| input_to_present mean | 16.679 | 16.679–16.679 | n/a |
| input_to_present p99 | 32.402 | 32.402–32.402 | n/a |
| cursor_to_present mean | 16.307 | 16.307–16.307 | n/a |
| cursor_to_present p99 | 17.871 | 17.871–17.871 | n/a |
| frame_start_to_submit mean | 1.534 | 1.534–1.534 | n/a |
| frame_start_to_submit p99 | 2.298 | 2.298–2.298 | n/a |
| submit_to_present mean | 14.862 | 14.862–14.862 | n/a |
| submit_to_present p99 | 16.395 | 16.395–16.395 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 16.495 | 17.342 | 18.116 | 18.422 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.00 | 1.00–1.00 | 2 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | not measured | not measured | 0.0532 |

Render device counters: unsupported by this backend.
