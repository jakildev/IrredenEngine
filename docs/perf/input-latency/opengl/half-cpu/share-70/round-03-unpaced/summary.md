| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 15.410 | 15.410–15.410 | n/a |
| frame p95 | 16.690 | 16.690–16.690 | n/a |
| frame p99 | 17.490 | 17.490–17.490 | n/a |
| steady frame avg | 15.560 | 15.560–15.560 | n/a |
| steady frame p95 | 16.850 | 16.850–16.850 | n/a |
| steady frame p99 | 17.490 | 17.490–17.490 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.060 | 0.060–0.060 | n/a |
| frame split RENDER | 1.178 | 1.178–1.178 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 14.172 | 14.172–14.172 | n/a |
| input_to_present mean | 31.955 | 31.955–31.955 | n/a |
| input_to_present p99 | 47.645 | 47.645–47.645 | n/a |
| cursor_to_present mean | 25.571 | 25.571–25.571 | n/a |
| cursor_to_present p99 | 27.945 | 27.945–27.945 | n/a |
| frame_start_to_submit mean | 6.682 | 6.682–6.682 | n/a |
| frame_start_to_submit p99 | 7.501 | 7.501–7.501 | n/a |
| submit_to_present mean | 24.335 | 24.335–24.335 | n/a |
| submit_to_present p99 | 26.882 | 26.882–26.882 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 15.561 | 16.847 | 17.492 | 17.538 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.90 | 0.90–0.90 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | not measured | not measured | 0.0976 |

Render device counters: unsupported by this backend.
