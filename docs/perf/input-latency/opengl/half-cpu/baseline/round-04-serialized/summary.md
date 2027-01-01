| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 20.250 | 20.250–20.250 | n/a |
| frame p95 | 20.810 | 20.810–20.810 | n/a |
| frame p99 | 21.410 | 21.410–21.410 | n/a |
| steady frame avg | 20.250 | 20.250–20.250 | n/a |
| steady frame p95 | 20.760 | 20.760–20.760 | n/a |
| steady frame p99 | 21.410 | 21.410–21.410 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.075 | 0.075–0.075 | n/a |
| frame split RENDER | 1.287 | 1.287–1.287 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 18.890 | 18.890–18.890 | n/a |
| input_to_present mean | 20.070 | 20.070–20.070 | n/a |
| input_to_present p99 | 21.218 | 21.218–21.218 | n/a |
| cursor_to_present mean | 14.671 | 14.671–14.671 | n/a |
| cursor_to_present p99 | 15.814 | 15.814–15.814 | n/a |
| frame_start_to_submit mean | 6.746 | 6.746–6.746 | n/a |
| frame_start_to_submit p99 | 7.481 | 7.481–7.481 | n/a |
| submit_to_present mean | 13.357 | 13.357–13.357 | n/a |
| submit_to_present p99 | 14.636 | 14.636–14.636 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 20.245 | 20.760 | 21.414 | 22.189 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.20 | 1.20–1.20 | 2 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | not measured | not measured | 0.0589 |

Render device counters: unsupported by this backend.
