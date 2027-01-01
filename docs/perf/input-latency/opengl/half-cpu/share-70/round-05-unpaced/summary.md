| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 15.460 | 15.460–15.460 | n/a |
| frame p95 | 16.950 | 16.950–16.950 | n/a |
| frame p99 | 17.400 | 17.400–17.400 | n/a |
| steady frame avg | 15.450 | 15.450–15.450 | n/a |
| steady frame p95 | 16.950 | 16.950–16.950 | n/a |
| steady frame p99 | 17.400 | 17.400–17.400 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.062 | 0.062–0.062 | n/a |
| frame split RENDER | 1.188 | 1.188–1.188 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 14.208 | 14.208–14.208 | n/a |
| input_to_present mean | 31.835 | 31.835–31.835 | n/a |
| input_to_present p99 | 46.107 | 46.107–46.107 | n/a |
| cursor_to_present mean | 25.332 | 25.332–25.332 | n/a |
| cursor_to_present p99 | 27.955 | 27.955–27.955 | n/a |
| frame_start_to_submit mean | 6.667 | 6.667–6.667 | n/a |
| frame_start_to_submit p99 | 7.349 | 7.349–7.349 | n/a |
| submit_to_present mean | 24.106 | 24.106–24.106 | n/a |
| submit_to_present p99 | 26.796 | 26.796–26.796 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 15.449 | 16.950 | 17.400 | 18.094 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.90 | 0.90–0.90 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | not measured | not measured | 0.0841 |

Render device counters: unsupported by this backend.
