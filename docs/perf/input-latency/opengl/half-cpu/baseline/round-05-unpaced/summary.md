| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 14.420 | 14.420–14.420 | n/a |
| frame p95 | 15.090 | 15.090–15.090 | n/a |
| frame p99 | 15.420 | 15.420–15.420 | n/a |
| steady frame avg | 14.410 | 14.410–14.410 | n/a |
| steady frame p95 | 15.020 | 15.020–15.020 | n/a |
| steady frame p99 | 15.400 | 15.400–15.400 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.050 | 0.050–0.050 | n/a |
| frame split RENDER | 1.083 | 1.083–1.083 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 13.288 | 13.288–13.288 | n/a |
| input_to_present mean | 30.640 | 30.640–30.640 | n/a |
| input_to_present p99 | 44.016 | 44.016–44.016 | n/a |
| cursor_to_present mean | 23.313 | 23.313–23.313 | n/a |
| cursor_to_present p99 | 24.824 | 24.824–24.824 | n/a |
| frame_start_to_submit mean | 6.533 | 6.533–6.533 | n/a |
| frame_start_to_submit p99 | 7.168 | 7.168–7.168 | n/a |
| submit_to_present mean | 22.195 | 22.195–22.195 | n/a |
| submit_to_present p99 | 23.710 | 23.710–23.710 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 14.413 | 15.020 | 15.401 | 15.424 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.90 | 0.90–0.90 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | not measured | not measured | 0.2718 |

Render device counters: unsupported by this backend.
