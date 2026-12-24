| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 16.350 | 16.350–16.350 | n/a |
| frame p95 | 17.030 | 17.030–17.030 | n/a |
| frame p99 | 17.780 | 17.780–17.780 | n/a |
| steady frame avg | 16.370 | 16.370–16.370 | n/a |
| steady frame p95 | 16.980 | 16.980–16.980 | n/a |
| steady frame p99 | 17.780 | 17.780–17.780 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.059 | 0.059–0.059 | n/a |
| frame split RENDER | 1.545 | 1.545–1.545 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 14.751 | 14.751–14.751 | n/a |
| input_to_present mean | 16.755 | 16.755–16.755 | n/a |
| input_to_present p99 | 31.665 | 31.665–31.665 | n/a |
| cursor_to_present mean | 16.445 | 16.445–16.445 | n/a |
| cursor_to_present p99 | 18.177 | 18.177–18.177 | n/a |
| frame_start_to_submit mean | 2.123 | 2.123–2.123 | n/a |
| frame_start_to_submit p99 | 3.454 | 3.454–3.454 | n/a |
| submit_to_present mean | 14.892 | 14.892–14.892 | n/a |
| submit_to_present p99 | 16.689 | 16.689–16.689 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 16.373 | 16.975 | 17.785 | 18.430 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.00 | 1.00–1.00 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | not measured | not measured | 0.0943 |

Render device counters: unsupported by this backend.
