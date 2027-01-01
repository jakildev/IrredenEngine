| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 15.310 | 15.310–15.310 | n/a |
| frame p95 | 16.000 | 16.000–16.000 | n/a |
| frame p99 | 16.600 | 16.600–16.600 | n/a |
| steady frame avg | 15.290 | 15.290–15.290 | n/a |
| steady frame p95 | 15.830 | 15.830–15.830 | n/a |
| steady frame p99 | 16.180 | 16.180–16.180 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.050 | 0.050–0.050 | n/a |
| frame split RENDER | 1.155 | 1.155–1.155 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 14.102 | 14.102–14.102 | n/a |
| input_to_present mean | 21.385 | 21.385–21.385 | n/a |
| input_to_present p99 | 35.846 | 35.846–35.846 | n/a |
| cursor_to_present mean | 14.751 | 14.751–14.751 | n/a |
| cursor_to_present p99 | 16.094 | 16.094–16.094 | n/a |
| frame_start_to_submit mean | 6.552 | 6.552–6.552 | n/a |
| frame_start_to_submit p99 | 7.428 | 7.428–7.428 | n/a |
| submit_to_present mean | 13.615 | 13.615–13.615 | n/a |
| submit_to_present p99 | 14.640 | 14.640–14.640 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 15.289 | 15.826 | 16.183 | 17.272 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.90 | 0.90–0.90 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | not measured | not measured | 0.2583 |

Render device counters: unsupported by this backend.
