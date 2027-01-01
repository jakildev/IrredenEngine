| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 20.140 | 20.140–20.140 | n/a |
| frame p95 | 20.860 | 20.860–20.860 | n/a |
| frame p99 | 21.450 | 21.450–21.450 | n/a |
| steady frame avg | 20.120 | 20.120–20.120 | n/a |
| steady frame p95 | 20.740 | 20.740–20.740 | n/a |
| steady frame p99 | 21.450 | 21.450–21.450 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.066 | 0.066–0.066 | n/a |
| frame split RENDER | 1.142 | 1.142–1.142 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 18.935 | 18.935–18.935 | n/a |
| input_to_present mean | 19.974 | 19.974–19.974 | n/a |
| input_to_present p99 | 21.319 | 21.319–21.319 | n/a |
| cursor_to_present mean | 14.590 | 14.590–14.590 | n/a |
| cursor_to_present p99 | 15.856 | 15.856–15.856 | n/a |
| frame_start_to_submit mean | 6.579 | 6.579–6.579 | n/a |
| frame_start_to_submit p99 | 7.348 | 7.348–7.348 | n/a |
| submit_to_present mean | 13.422 | 13.422–13.422 | n/a |
| submit_to_present p99 | 14.511 | 14.511–14.511 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 20.119 | 20.738 | 21.447 | 21.620 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.20 | 1.20–1.20 | 2 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | not measured | not measured | 0.0791 |

Render device counters: unsupported by this backend.
