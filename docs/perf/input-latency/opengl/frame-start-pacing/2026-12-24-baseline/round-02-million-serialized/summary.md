| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 16.510 | 16.510–16.510 | n/a |
| frame p95 | 17.960 | 17.960–17.960 | n/a |
| frame p99 | 18.730 | 18.730–18.730 | n/a |
| steady frame avg | 16.530 | 16.530–16.530 | n/a |
| steady frame p95 | 18.040 | 18.040–18.040 | n/a |
| steady frame p99 | 18.720 | 18.720–18.720 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.048 | 0.048–0.048 | n/a |
| frame split RENDER | 1.344 | 1.344–1.344 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 15.117 | 15.117–15.117 | n/a |
| input_to_present mean | 16.797 | 16.797–16.797 | n/a |
| input_to_present p99 | 32.292 | 32.292–32.292 | n/a |
| cursor_to_present mean | 16.364 | 16.364–16.364 | n/a |
| cursor_to_present p99 | 18.479 | 18.479–18.479 | n/a |
| frame_start_to_submit mean | 1.435 | 1.435–1.435 | n/a |
| frame_start_to_submit p99 | 1.959 | 1.959–1.959 | n/a |
| submit_to_present mean | 15.006 | 15.006–15.006 | n/a |
| submit_to_present p99 | 16.768 | 16.768–16.768 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 16.534 | 18.044 | 18.717 | 18.750 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.00 | 1.00–1.00 | 2 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | not measured | not measured | 0.3752 |

Render device counters: unsupported by this backend.
