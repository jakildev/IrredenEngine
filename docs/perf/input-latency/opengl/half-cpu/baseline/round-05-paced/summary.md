| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 16.480 | 16.480–16.480 | n/a |
| frame p95 | 17.100 | 17.100–17.100 | n/a |
| frame p99 | 17.590 | 17.590–17.590 | n/a |
| steady frame avg | 16.460 | 16.460–16.460 | n/a |
| steady frame p95 | 17.030 | 17.030–17.030 | n/a |
| steady frame p99 | 17.590 | 17.590–17.590 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.054 | 0.054–0.054 | n/a |
| frame split RENDER | 1.201 | 1.201–1.201 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 15.220 | 15.220–15.220 | n/a |
| input_to_present mean | 20.403 | 20.403–20.403 | n/a |
| input_to_present p99 | 36.159 | 36.159–36.159 | n/a |
| cursor_to_present mean | 14.702 | 14.702–14.702 | n/a |
| cursor_to_present p99 | 16.016 | 16.016–16.016 | n/a |
| frame_start_to_submit mean | 6.611 | 6.611–6.611 | n/a |
| frame_start_to_submit p99 | 7.756 | 7.756–7.756 | n/a |
| submit_to_present mean | 13.511 | 13.511–13.511 | n/a |
| submit_to_present p99 | 14.786 | 14.786–14.786 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 16.460 | 17.029 | 17.588 | 18.566 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.00 | 1.00–1.00 | 2 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | not measured | not measured | 0.2032 |

Render device counters: unsupported by this backend.
