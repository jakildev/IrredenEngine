| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 16.590 | 16.590–16.590 | n/a |
| frame p95 | 17.810 | 17.810–17.810 | n/a |
| frame p99 | 18.370 | 18.370–18.370 | n/a |
| steady frame avg | 16.660 | 16.660–16.660 | n/a |
| steady frame p95 | 17.820 | 17.820–17.820 | n/a |
| steady frame p99 | 18.370 | 18.370–18.370 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.050 | 0.050–0.050 | n/a |
| frame split RENDER | 1.353 | 1.353–1.353 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 15.186 | 15.186–15.186 | n/a |
| input_to_present mean | 16.779 | 16.779–16.779 | n/a |
| input_to_present p99 | 32.682 | 32.682–32.682 | n/a |
| cursor_to_present mean | 16.482 | 16.482–16.482 | n/a |
| cursor_to_present p99 | 18.069 | 18.069–18.069 | n/a |
| frame_start_to_submit mean | 1.465 | 1.465–1.465 | n/a |
| frame_start_to_submit p99 | 1.878 | 1.878–1.878 | n/a |
| submit_to_present mean | 15.100 | 15.100–15.100 | n/a |
| submit_to_present p99 | 16.734 | 16.734–16.734 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 16.660 | 17.820 | 18.365 | 18.781 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.00 | 1.00–1.00 | 2 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | not measured | not measured | 0.0576 |

Render device counters: unsupported by this backend.
