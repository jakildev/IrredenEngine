| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 20.140 | 20.140–20.140 | n/a |
| frame p95 | 20.760 | 20.760–20.760 | n/a |
| frame p99 | 21.320 | 21.320–21.320 | n/a |
| steady frame avg | 20.140 | 20.140–20.140 | n/a |
| steady frame p95 | 20.670 | 20.670–20.670 | n/a |
| steady frame p99 | 21.170 | 21.170–21.170 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.065 | 0.065–0.065 | n/a |
| frame split RENDER | 1.172 | 1.172–1.172 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 18.904 | 18.904–18.904 | n/a |
| input_to_present mean | 20.007 | 20.007–20.007 | n/a |
| input_to_present p99 | 21.057 | 21.057–21.057 | n/a |
| cursor_to_present mean | 14.625 | 14.625–14.625 | n/a |
| cursor_to_present p99 | 15.651 | 15.651–15.651 | n/a |
| frame_start_to_submit mean | 6.598 | 6.598–6.598 | n/a |
| frame_start_to_submit p99 | 7.526 | 7.526–7.526 | n/a |
| submit_to_present mean | 13.434 | 13.434–13.434 | n/a |
| submit_to_present p99 | 14.394 | 14.394–14.394 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 20.144 | 20.666 | 21.167 | 22.038 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.20 | 1.20–1.20 | 2 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | not measured | not measured | 0.0572 |

Render device counters: unsupported by this backend.
