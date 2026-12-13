| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 308.150 | 308.150–308.150 | n/a |
| frame p95 | 341.550 | 341.550–341.550 | n/a |
| frame p99 | 370.220 | 370.220–370.220 | n/a |
| steady frame avg | 308.530 | 308.530–308.530 | n/a |
| steady frame p95 | 339.750 | 339.750–339.750 | n/a |
| steady frame p99 | 362.990 | 362.990–362.990 | n/a |
| frame split INPUT | 0.030 | 0.030–0.030 | n/a |
| frame split UPDATE | 283.447 | 283.447–283.447 | n/a |
| frame split RENDER | 9.130 | 9.130–9.130 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 15.542 | 15.542–15.542 | n/a |
| input_to_present mean | 59.620 | 59.620–59.620 | n/a |
| input_to_present p99 | 84.000 | 84.000–84.000 | n/a |
| cursor_to_present mean | 24.178 | 24.178–24.178 | n/a |
| cursor_to_present p99 | 46.475 | 46.475–46.475 | n/a |
| frame_start_to_submit mean | 293.225 | 293.225–293.225 | n/a |
| frame_start_to_submit p99 | 345.850 | 345.850–345.850 | n/a |
| submit_to_present mean | 15.192 | 15.192–15.192 | n/a |
| submit_to_present p99 | 38.697 | 38.697–38.697 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 308.529 | 339.749 | 362.993 | 370.506 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 8.00 | 8.00–8.00 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | 0.542 |

Render device counters: unsupported by this backend.
