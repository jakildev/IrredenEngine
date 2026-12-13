| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 289.060 | 289.060–289.060 | n/a |
| frame p95 | 313.920 | 313.920–313.920 | n/a |
| frame p99 | 326.490 | 326.490–326.490 | n/a |
| steady frame avg | 289.020 | 289.020–289.020 | n/a |
| steady frame p95 | 313.930 | 313.930–313.930 | n/a |
| steady frame p99 | 326.490 | 326.490–326.490 | n/a |
| frame split INPUT | 0.025 | 0.025–0.025 | n/a |
| frame split UPDATE | 279.001 | 279.001–279.001 | n/a |
| frame split RENDER | 8.925 | 8.925–8.925 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 1.108 | 1.108–1.108 | n/a |
| input_to_present mean | 58.088 | 58.088–58.088 | n/a |
| input_to_present p99 | 80.863 | 80.863–80.863 | n/a |
| cursor_to_present mean | 23.027 | 23.027–23.027 | n/a |
| cursor_to_present p99 | 47.375 | 47.375–47.375 | n/a |
| frame_start_to_submit mean | 288.825 | 288.825–288.825 | n/a |
| frame_start_to_submit p99 | 326.456 | 326.456–326.456 | n/a |
| submit_to_present mean | 14.292 | 14.292–14.292 | n/a |
| submit_to_present p99 | 39.845 | 39.845–39.845 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 289.016 | 313.934 | 326.493 | 346.472 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 8.00 | 8.00–8.00 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | 0.5911 |

Render device counters: unsupported by this backend.
