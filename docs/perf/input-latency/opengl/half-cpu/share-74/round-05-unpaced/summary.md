| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 14.430 | 14.430–14.430 | n/a |
| frame p95 | 15.000 | 15.000–15.000 | n/a |
| frame p99 | 15.610 | 15.610–15.610 | n/a |
| steady frame avg | 14.380 | 14.380–14.380 | n/a |
| steady frame p95 | 14.940 | 14.940–14.940 | n/a |
| steady frame p99 | 15.280 | 15.280–15.280 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.048 | 0.048–0.048 | n/a |
| frame split RENDER | 1.088 | 1.088–1.088 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 13.298 | 13.298–13.298 | n/a |
| input_to_present mean | 30.658 | 30.658–30.658 | n/a |
| input_to_present p99 | 44.634 | 44.634–44.634 | n/a |
| cursor_to_present mean | 23.253 | 23.253–23.253 | n/a |
| cursor_to_present p99 | 24.658 | 24.658–24.658 | n/a |
| frame_start_to_submit mean | 6.528 | 6.528–6.528 | n/a |
| frame_start_to_submit p99 | 7.419 | 7.419–7.419 | n/a |
| submit_to_present mean | 22.136 | 22.136–22.136 | n/a |
| submit_to_present p99 | 23.512 | 23.512–23.512 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 14.380 | 14.945 | 15.283 | 15.650 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.90 | 0.90–0.90 | 2 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | not measured | not measured | 10.964 |

Render device counters: unsupported by this backend.
