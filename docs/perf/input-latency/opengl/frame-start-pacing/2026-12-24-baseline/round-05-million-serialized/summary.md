| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 16.470 | 16.470–16.470 | n/a |
| frame p95 | 17.490 | 17.490–17.490 | n/a |
| frame p99 | 18.290 | 18.290–18.290 | n/a |
| steady frame avg | 16.460 | 16.460–16.460 | n/a |
| steady frame p95 | 17.530 | 17.530–17.530 | n/a |
| steady frame p99 | 18.290 | 18.290–18.290 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.047 | 0.047–0.047 | n/a |
| frame split RENDER | 1.321 | 1.321–1.321 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 15.102 | 15.102–15.102 | n/a |
| input_to_present mean | 16.587 | 16.587–16.587 | n/a |
| input_to_present p99 | 32.394 | 32.394–32.394 | n/a |
| cursor_to_present mean | 16.297 | 16.297–16.297 | n/a |
| cursor_to_present p99 | 18.101 | 18.101–18.101 | n/a |
| frame_start_to_submit mean | 1.414 | 1.414–1.414 | n/a |
| frame_start_to_submit p99 | 1.752 | 1.752–1.752 | n/a |
| submit_to_present mean | 14.959 | 14.959–14.959 | n/a |
| submit_to_present p99 | 16.505 | 16.505–16.505 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 16.463 | 17.526 | 18.286 | 18.496 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.00 | 1.00–1.00 | 2 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | not measured | not measured | 0.1327 |

Render device counters: unsupported by this backend.
