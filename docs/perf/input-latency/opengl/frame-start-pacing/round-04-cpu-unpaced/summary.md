| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 285.340 | 285.340–285.340 | n/a |
| frame p95 | 305.090 | 305.090–305.090 | n/a |
| frame p99 | 327.440 | 327.440–327.440 | n/a |
| steady frame avg | 284.190 | 284.190–284.190 | n/a |
| steady frame p95 | 303.020 | 303.020–303.020 | n/a |
| steady frame p99 | 318.730 | 318.730–318.730 | n/a |
| frame split INPUT | 0.025 | 0.025–0.025 | n/a |
| frame split UPDATE | 275.267 | 275.267–275.267 | n/a |
| frame split RENDER | 8.924 | 8.924–8.924 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 1.126 | 1.126–1.126 | n/a |
| input_to_present mean | 57.392 | 57.392–57.392 | n/a |
| input_to_present p99 | 78.335 | 78.335–78.335 | n/a |
| cursor_to_present mean | 22.960 | 22.960–22.960 | n/a |
| cursor_to_present p99 | 43.654 | 43.654–43.654 | n/a |
| frame_start_to_submit mean | 284.151 | 284.151–284.151 | n/a |
| frame_start_to_submit p99 | 318.691 | 318.691–318.691 | n/a |
| submit_to_present mean | 14.273 | 14.273–14.273 | n/a |
| submit_to_present p99 | 35.022 | 35.022–35.022 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 284.194 | 303.023 | 318.727 | 324.497 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 8.00 | 8.00–8.00 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | 1.2938 |

Render device counters: unsupported by this backend.
