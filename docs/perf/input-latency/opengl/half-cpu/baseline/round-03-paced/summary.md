| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 16.460 | 16.460–16.460 | n/a |
| frame p95 | 16.910 | 16.910–16.910 | n/a |
| frame p99 | 17.260 | 17.260–17.260 | n/a |
| steady frame avg | 16.450 | 16.450–16.450 | n/a |
| steady frame p95 | 16.920 | 16.920–16.920 | n/a |
| steady frame p99 | 17.260 | 17.260–17.260 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.051 | 0.051–0.051 | n/a |
| frame split RENDER | 1.107 | 1.107–1.107 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 15.298 | 15.298–15.298 | n/a |
| input_to_present mean | 20.272 | 20.272–20.272 | n/a |
| input_to_present p99 | 35.719 | 35.719–35.719 | n/a |
| cursor_to_present mean | 14.651 | 14.651–14.651 | n/a |
| cursor_to_present p99 | 15.796 | 15.796–15.796 | n/a |
| frame_start_to_submit mean | 6.543 | 6.543–6.543 | n/a |
| frame_start_to_submit p99 | 7.309 | 7.309–7.309 | n/a |
| submit_to_present mean | 13.517 | 13.517–13.517 | n/a |
| submit_to_present p99 | 14.624 | 14.624–14.624 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 16.445 | 16.919 | 17.264 | 19.068 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.00 | 1.00–1.00 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | not measured | not measured | 0.1001 |

Render device counters: unsupported by this backend.
