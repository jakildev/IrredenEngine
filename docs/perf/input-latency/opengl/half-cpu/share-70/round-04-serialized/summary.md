| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 21.110 | 21.110–21.110 | n/a |
| frame p95 | 22.190 | 22.190–22.190 | n/a |
| frame p99 | 22.880 | 22.880–22.880 | n/a |
| steady frame avg | 21.050 | 21.050–21.050 | n/a |
| steady frame p95 | 22.020 | 22.020–22.020 | n/a |
| steady frame p99 | 22.800 | 22.800–22.800 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.077 | 0.077–0.077 | n/a |
| frame split RENDER | 1.305 | 1.305–1.305 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 19.728 | 19.728–19.728 | n/a |
| input_to_present mean | 20.877 | 20.877–20.877 | n/a |
| input_to_present p99 | 22.689 | 22.689–22.689 | n/a |
| cursor_to_present mean | 15.484 | 15.484–15.484 | n/a |
| cursor_to_present p99 | 17.265 | 17.265–17.265 | n/a |
| frame_start_to_submit mean | 6.740 | 6.740–6.740 | n/a |
| frame_start_to_submit p99 | 7.470 | 7.470–7.470 | n/a |
| submit_to_present mean | 14.174 | 14.174–14.174 | n/a |
| submit_to_present p99 | 15.479 | 15.479–15.479 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 21.048 | 22.020 | 22.805 | 23.006 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.30 | 1.30–1.30 | 2 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | not measured | not measured | 0.1714 |

Render device counters: unsupported by this backend.
