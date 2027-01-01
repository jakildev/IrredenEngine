| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 16.440 | 16.440–16.440 | n/a |
| frame p95 | 16.990 | 16.990–16.990 | n/a |
| frame p99 | 17.330 | 17.330–17.330 | n/a |
| steady frame avg | 16.420 | 16.420–16.420 | n/a |
| steady frame p95 | 16.920 | 16.920–16.920 | n/a |
| steady frame p99 | 17.330 | 17.330–17.330 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.055 | 0.055–0.055 | n/a |
| frame split RENDER | 1.176 | 1.176–1.176 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 15.208 | 15.208–15.208 | n/a |
| input_to_present mean | 20.267 | 20.267–20.267 | n/a |
| input_to_present p99 | 35.788 | 35.788–35.788 | n/a |
| cursor_to_present mean | 14.637 | 14.637–14.637 | n/a |
| cursor_to_present p99 | 15.646 | 15.646–15.646 | n/a |
| frame_start_to_submit mean | 6.593 | 6.593–6.593 | n/a |
| frame_start_to_submit p99 | 7.476 | 7.476–7.476 | n/a |
| submit_to_present mean | 13.464 | 13.464–13.464 | n/a |
| submit_to_present p99 | 14.502 | 14.502–14.502 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 16.416 | 16.919 | 17.330 | 18.526 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.00 | 1.00–1.00 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | not measured | not measured | 0.1255 |

Render device counters: unsupported by this backend.
