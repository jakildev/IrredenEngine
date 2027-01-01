| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 16.440 | 16.440–16.440 | n/a |
| frame p95 | 16.900 | 16.900–16.900 | n/a |
| frame p99 | 17.270 | 17.270–17.270 | n/a |
| steady frame avg | 16.430 | 16.430–16.430 | n/a |
| steady frame p95 | 16.890 | 16.890–16.890 | n/a |
| steady frame p99 | 17.270 | 17.270–17.270 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.052 | 0.052–0.052 | n/a |
| frame split RENDER | 1.138 | 1.138–1.138 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 15.250 | 15.250–15.250 | n/a |
| input_to_present mean | 20.267 | 20.267–20.267 | n/a |
| input_to_present p99 | 36.205 | 36.205–36.205 | n/a |
| cursor_to_present mean | 14.639 | 14.639–14.639 | n/a |
| cursor_to_present p99 | 15.691 | 15.691–15.691 | n/a |
| frame_start_to_submit mean | 6.570 | 6.570–6.570 | n/a |
| frame_start_to_submit p99 | 7.162 | 7.162–7.162 | n/a |
| submit_to_present mean | 13.483 | 13.483–13.483 | n/a |
| submit_to_present p99 | 14.586 | 14.586–14.586 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 16.428 | 16.887 | 17.273 | 18.372 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.00 | 1.00–1.00 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | not measured | not measured | 0.2082 |

Render device counters: unsupported by this backend.
