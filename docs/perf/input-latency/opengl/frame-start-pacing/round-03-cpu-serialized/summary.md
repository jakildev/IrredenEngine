| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 298.930 | 298.930–298.930 | n/a |
| frame p95 | 323.640 | 323.640–323.640 | n/a |
| frame p99 | 333.650 | 333.650–333.650 | n/a |
| steady frame avg | 298.540 | 298.540–298.540 | n/a |
| steady frame p95 | 323.020 | 323.020–323.020 | n/a |
| steady frame p99 | 329.750 | 329.750–329.750 | n/a |
| frame split INPUT | 0.025 | 0.025–0.025 | n/a |
| frame split UPDATE | 276.823 | 276.823–276.823 | n/a |
| frame split RENDER | 9.008 | 9.008–9.008 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 13.079 | 13.079–13.079 | n/a |
| input_to_present mean | 55.815 | 55.815–55.815 | n/a |
| input_to_present p99 | 80.052 | 80.052–80.052 | n/a |
| cursor_to_present mean | 21.055 | 21.055–21.055 | n/a |
| cursor_to_present p99 | 45.047 | 45.047–45.047 | n/a |
| frame_start_to_submit mean | 286.157 | 286.157–286.157 | n/a |
| frame_start_to_submit p99 | 315.726 | 315.726–315.726 | n/a |
| submit_to_present mean | 12.279 | 12.279–12.279 | n/a |
| submit_to_present p99 | 37.096 | 37.096–37.096 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 298.542 | 323.016 | 329.747 | 335.260 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 8.00 | 8.00–8.00 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | 0.1018 |

Render device counters: unsupported by this backend.
