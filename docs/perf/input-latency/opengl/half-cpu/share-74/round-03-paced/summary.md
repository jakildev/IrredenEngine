| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 15.300 | 15.300–15.300 | n/a |
| frame p95 | 15.920 | 15.920–15.920 | n/a |
| frame p99 | 16.310 | 16.310–16.310 | n/a |
| steady frame avg | 15.290 | 15.290–15.290 | n/a |
| steady frame p95 | 15.940 | 15.940–15.940 | n/a |
| steady frame p99 | 16.310 | 16.310–16.310 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.050 | 0.050–0.050 | n/a |
| frame split RENDER | 1.146 | 1.146–1.146 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 14.099 | 14.099–14.099 | n/a |
| input_to_present mean | 21.376 | 21.376–21.376 | n/a |
| input_to_present p99 | 35.776 | 35.776–35.776 | n/a |
| cursor_to_present mean | 14.753 | 14.753–14.753 | n/a |
| cursor_to_present p99 | 15.847 | 15.847–15.847 | n/a |
| frame_start_to_submit mean | 6.543 | 6.543–6.543 | n/a |
| frame_start_to_submit p99 | 7.325 | 7.325–7.325 | n/a |
| submit_to_present mean | 13.622 | 13.622–13.622 | n/a |
| submit_to_present p99 | 14.412 | 14.412–14.412 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 15.293 | 15.937 | 16.313 | 17.181 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.90 | 0.90–0.90 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | not measured | not measured | 0.652 |

Render device counters: unsupported by this backend.
