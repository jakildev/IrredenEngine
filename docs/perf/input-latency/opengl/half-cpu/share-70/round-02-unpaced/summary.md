| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 15.500 | 15.500–15.500 | n/a |
| frame p95 | 16.850 | 16.850–16.850 | n/a |
| frame p99 | 17.470 | 17.470–17.470 | n/a |
| steady frame avg | 15.360 | 15.360–15.360 | n/a |
| steady frame p95 | 16.820 | 16.820–16.820 | n/a |
| steady frame p99 | 17.290 | 17.290–17.290 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.059 | 0.059–0.059 | n/a |
| frame split RENDER | 1.193 | 1.193–1.193 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 14.248 | 14.248–14.248 | n/a |
| input_to_present mean | 31.817 | 31.817–31.817 | n/a |
| input_to_present p99 | 48.084 | 48.084–48.084 | n/a |
| cursor_to_present mean | 25.182 | 25.182–25.182 | n/a |
| cursor_to_present p99 | 28.238 | 28.238–28.238 | n/a |
| frame_start_to_submit mean | 6.625 | 6.625–6.625 | n/a |
| frame_start_to_submit p99 | 7.236 | 7.236–7.236 | n/a |
| submit_to_present mean | 23.997 | 23.997–23.997 | n/a |
| submit_to_present p99 | 26.691 | 26.691–26.691 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 15.359 | 16.816 | 17.289 | 17.480 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.90 | 0.90–0.90 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | not measured | not measured | 0.1443 |

Render device counters: unsupported by this backend.
