| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 18.640 | 18.640–18.640 | n/a |
| frame p95 | 22.780 | 22.780–22.780 | n/a |
| frame p99 | 23.800 | 23.800–23.800 | n/a |
| steady frame avg | 18.390 | 18.390–18.390 | n/a |
| steady frame p95 | 22.000 | 22.000–22.000 | n/a |
| steady frame p99 | 23.200 | 23.200–23.200 | n/a |
| frame split INPUT | 0.007 | 0.007–0.007 | n/a |
| frame split UPDATE | 0.060 | 0.060–0.060 | n/a |
| frame split RENDER | 1.527 | 1.527–1.527 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 17.049 | 17.049–17.049 | n/a |
| input_to_present mean | 36.705 | 36.705–36.705 | n/a |
| input_to_present p99 | 42.621 | 42.621–42.621 | n/a |
| cursor_to_present mean | 36.612 | 36.612–36.612 | n/a |
| cursor_to_present p99 | 42.557 | 42.557–42.557 | n/a |
| frame_start_to_submit mean | 1.634 | 1.634–1.634 | n/a |
| frame_start_to_submit p99 | 2.779 | 2.779–2.779 | n/a |
| submit_to_present mean | 35.086 | 35.086–35.086 | n/a |
| submit_to_present p99 | 41.135 | 41.135–41.135 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 18.393 | 21.999 | 23.200 | 23.607 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.10 | 1.10–1.10 | 2 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 223 / 225 | 1 | 0.0857 |

Render device counters: unsupported by this backend.
