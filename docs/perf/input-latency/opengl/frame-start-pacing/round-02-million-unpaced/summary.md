| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 18.000 | 18.000–18.000 | n/a |
| frame p95 | 21.160 | 21.160–21.160 | n/a |
| frame p99 | 22.110 | 22.110–22.110 | n/a |
| steady frame avg | 18.030 | 18.030–18.030 | n/a |
| steady frame p95 | 21.200 | 21.200–21.200 | n/a |
| steady frame p99 | 22.110 | 22.110–22.110 | n/a |
| frame split INPUT | 0.006 | 0.006–0.006 | n/a |
| frame split UPDATE | 0.059 | 0.059–0.059 | n/a |
| frame split RENDER | 1.471 | 1.471–1.471 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 16.461 | 16.461–16.461 | n/a |
| input_to_present mean | 36.059 | 36.059–36.059 | n/a |
| input_to_present p99 | 40.597 | 40.597–40.597 | n/a |
| cursor_to_present mean | 35.822 | 35.822–35.822 | n/a |
| cursor_to_present p99 | 39.948 | 39.948–39.948 | n/a |
| frame_start_to_submit mean | 1.681 | 1.681–1.681 | n/a |
| frame_start_to_submit p99 | 2.434 | 2.434–2.434 | n/a |
| submit_to_present mean | 34.323 | 34.323–34.323 | n/a |
| submit_to_present p99 | 38.255 | 38.255–38.255 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 18.029 | 21.198 | 22.107 | 22.782 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.10 | 1.10–1.10 | 2 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 223 / 225 | 1 | 0.0849 |

Render device counters: unsupported by this backend.
