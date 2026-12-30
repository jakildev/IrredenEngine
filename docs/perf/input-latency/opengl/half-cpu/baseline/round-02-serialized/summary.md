| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 20.080 | 20.080–20.080 | n/a |
| frame p95 | 20.690 | 20.690–20.690 | n/a |
| frame p99 | 21.180 | 21.180–21.180 | n/a |
| steady frame avg | 20.070 | 20.070–20.070 | n/a |
| steady frame p95 | 20.610 | 20.610–20.610 | n/a |
| steady frame p99 | 20.980 | 20.980–20.980 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.065 | 0.065–0.065 | n/a |
| frame split RENDER | 1.163 | 1.163–1.163 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 18.854 | 18.854–18.854 | n/a |
| input_to_present mean | 19.930 | 19.930–19.930 | n/a |
| input_to_present p99 | 20.803 | 20.803–20.803 | n/a |
| cursor_to_present mean | 14.547 | 14.547–14.547 | n/a |
| cursor_to_present p99 | 15.376 | 15.376–15.376 | n/a |
| frame_start_to_submit mean | 6.582 | 6.582–6.582 | n/a |
| frame_start_to_submit p99 | 7.495 | 7.495–7.495 | n/a |
| submit_to_present mean | 13.373 | 13.373–13.373 | n/a |
| submit_to_present p99 | 14.283 | 14.283–14.283 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 20.070 | 20.608 | 20.985 | 21.435 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.20 | 1.20–1.20 | 2 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | not measured | not measured | 0.209 |

Render device counters: unsupported by this backend.
