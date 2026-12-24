| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 16.280 | 16.280–16.280 | n/a |
| frame p95 | 17.030 | 17.030–17.030 | n/a |
| frame p99 | 18.100 | 18.100–18.100 | n/a |
| steady frame avg | 16.310 | 16.310–16.310 | n/a |
| steady frame p95 | 17.120 | 17.120–17.120 | n/a |
| steady frame p99 | 18.100 | 18.100–18.100 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.051 | 0.051–0.051 | n/a |
| frame split RENDER | 1.382 | 1.382–1.382 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 14.849 | 14.849–14.849 | n/a |
| input_to_present mean | 16.856 | 16.856–16.856 | n/a |
| input_to_present p99 | 32.258 | 32.258–32.258 | n/a |
| cursor_to_present mean | 16.420 | 16.420–16.420 | n/a |
| cursor_to_present p99 | 19.263 | 19.263–19.263 | n/a |
| frame_start_to_submit mean | 1.963 | 1.963–1.963 | n/a |
| frame_start_to_submit p99 | 3.684 | 3.684–3.684 | n/a |
| submit_to_present mean | 14.979 | 14.979–14.979 | n/a |
| submit_to_present p99 | 17.620 | 17.620–17.620 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 16.306 | 17.118 | 18.097 | 18.652 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.00 | 1.00–1.00 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | not measured | not measured | 0.5862 |

Render device counters: unsupported by this backend.
