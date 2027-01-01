| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 20.120 | 20.120–20.120 | n/a |
| frame p95 | 20.750 | 20.750–20.750 | n/a |
| frame p99 | 21.020 | 21.020–21.020 | n/a |
| steady frame avg | 20.130 | 20.130–20.130 | n/a |
| steady frame p95 | 20.720 | 20.720–20.720 | n/a |
| steady frame p99 | 20.970 | 20.970–20.970 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.064 | 0.064–0.064 | n/a |
| frame split RENDER | 1.134 | 1.134–1.134 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 18.919 | 18.919–18.919 | n/a |
| input_to_present mean | 19.989 | 19.989–19.989 | n/a |
| input_to_present p99 | 20.858 | 20.858–20.858 | n/a |
| cursor_to_present mean | 14.607 | 14.607–14.607 | n/a |
| cursor_to_present p99 | 15.464 | 15.464–15.464 | n/a |
| frame_start_to_submit mean | 6.561 | 6.561–6.561 | n/a |
| frame_start_to_submit p99 | 7.506 | 7.506–7.506 | n/a |
| submit_to_present mean | 13.454 | 13.454–13.454 | n/a |
| submit_to_present p99 | 14.270 | 14.270–14.270 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 20.128 | 20.717 | 20.967 | 21.028 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.20 | 1.20–1.20 | 2 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | not measured | not measured | 0.1562 |

Render device counters: unsupported by this backend.
