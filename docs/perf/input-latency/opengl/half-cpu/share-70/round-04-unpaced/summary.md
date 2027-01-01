| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 15.450 | 15.450–15.450 | n/a |
| frame p95 | 16.860 | 16.860–16.860 | n/a |
| frame p99 | 17.580 | 17.580–17.580 | n/a |
| steady frame avg | 15.610 | 15.610–15.610 | n/a |
| steady frame p95 | 16.940 | 16.940–16.940 | n/a |
| steady frame p99 | 17.580 | 17.580–17.580 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.061 | 0.061–0.061 | n/a |
| frame split RENDER | 1.229 | 1.229–1.229 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 14.160 | 14.160–14.160 | n/a |
| input_to_present mean | 32.185 | 32.185–32.185 | n/a |
| input_to_present p99 | 48.047 | 48.047–48.047 | n/a |
| cursor_to_present mean | 25.665 | 25.665–25.665 | n/a |
| cursor_to_present p99 | 27.867 | 27.867–27.867 | n/a |
| frame_start_to_submit mean | 6.737 | 6.737–6.737 | n/a |
| frame_start_to_submit p99 | 7.405 | 7.405–7.405 | n/a |
| submit_to_present mean | 24.368 | 24.368–24.368 | n/a |
| submit_to_present p99 | 26.485 | 26.485–26.485 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 15.607 | 16.943 | 17.580 | 17.700 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.90 | 0.90–0.90 | 2 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | not measured | not measured | 0.1161 |

Render device counters: unsupported by this backend.
