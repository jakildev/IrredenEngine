| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 16.480 | 16.480–16.480 | n/a |
| frame p95 | 17.240 | 17.240–17.240 | n/a |
| frame p99 | 17.790 | 17.790–17.790 | n/a |
| steady frame avg | 16.470 | 16.470–16.470 | n/a |
| steady frame p95 | 17.210 | 17.210–17.210 | n/a |
| steady frame p99 | 17.790 | 17.790–17.790 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.052 | 0.052–0.052 | n/a |
| frame split RENDER | 1.145 | 1.145–1.145 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 15.281 | 15.281–15.281 | n/a |
| input_to_present mean | 20.539 | 20.539–20.539 | n/a |
| input_to_present p99 | 36.321 | 36.321–36.321 | n/a |
| cursor_to_present mean | 14.686 | 14.686–14.686 | n/a |
| cursor_to_present p99 | 16.013 | 16.013–16.013 | n/a |
| frame_start_to_submit mean | 6.603 | 6.603–6.603 | n/a |
| frame_start_to_submit p99 | 7.778 | 7.778–7.778 | n/a |
| submit_to_present mean | 13.507 | 13.507–13.507 | n/a |
| submit_to_present p99 | 14.647 | 14.647–14.647 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 16.471 | 17.207 | 17.789 | 18.628 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.00 | 1.00–1.00 | 2 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | not measured | not measured | 0.0661 |

Render device counters: unsupported by this backend.
