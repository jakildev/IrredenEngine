| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 18.160 | 18.160–18.160 | n/a |
| frame p95 | 21.050 | 21.050–21.050 | n/a |
| frame p99 | 22.970 | 22.970–22.970 | n/a |
| steady frame avg | 18.130 | 18.130–18.130 | n/a |
| steady frame p95 | 21.130 | 21.130–21.130 | n/a |
| steady frame p99 | 22.190 | 22.190–22.190 | n/a |
| frame split INPUT | 0.007 | 0.007–0.007 | n/a |
| frame split UPDATE | 0.060 | 0.060–0.060 | n/a |
| frame split RENDER | 1.492 | 1.492–1.492 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 16.598 | 16.598–16.598 | n/a |
| input_to_present mean | 36.158 | 36.158–36.158 | n/a |
| input_to_present p99 | 41.440 | 41.440–41.440 | n/a |
| cursor_to_present mean | 36.061 | 36.061–36.061 | n/a |
| cursor_to_present p99 | 41.248 | 41.248–41.248 | n/a |
| frame_start_to_submit mean | 1.633 | 1.633–1.633 | n/a |
| frame_start_to_submit p99 | 3.081 | 3.081–3.081 | n/a |
| submit_to_present mean | 34.538 | 34.538–34.538 | n/a |
| submit_to_present p99 | 39.321 | 39.321–39.321 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 18.132 | 21.127 | 22.190 | 23.239 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.10 | 1.10–1.10 | 2 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 223 / 225 | 1 | 0.0697 |

Render device counters: unsupported by this backend.
