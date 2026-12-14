| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 283.270 | 283.270–283.270 | n/a |
| frame p95 | 302.320 | 302.320–302.320 | n/a |
| frame p99 | 321.440 | 321.440–321.440 | n/a |
| steady frame avg | 282.530 | 282.530–282.530 | n/a |
| steady frame p95 | 301.900 | 301.900–301.900 | n/a |
| steady frame p99 | 315.140 | 315.140–315.140 | n/a |
| frame split INPUT | 0.024 | 0.024–0.024 | n/a |
| frame split UPDATE | 273.272 | 273.272–273.272 | n/a |
| frame split RENDER | 8.863 | 8.863–8.863 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 1.108 | 1.108–1.108 | n/a |
| input_to_present mean | 59.026 | 59.026–59.026 | n/a |
| input_to_present p99 | 77.728 | 77.728–77.728 | n/a |
| cursor_to_present mean | 24.712 | 24.712–24.712 | n/a |
| cursor_to_present p99 | 42.870 | 42.870–42.870 | n/a |
| frame_start_to_submit mean | 282.436 | 282.436–282.436 | n/a |
| frame_start_to_submit p99 | 315.105 | 315.105–315.105 | n/a |
| submit_to_present mean | 16.079 | 16.079–16.079 | n/a |
| submit_to_present p99 | 34.297 | 34.297–34.297 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 282.534 | 301.896 | 315.137 | 324.742 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 8.00 | 8.00–8.00 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | 0.1185 |

Render device counters: unsupported by this backend.
