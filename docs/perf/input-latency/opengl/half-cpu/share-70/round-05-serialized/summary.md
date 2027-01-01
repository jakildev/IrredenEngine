| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 20.910 | 20.910–20.910 | n/a |
| frame p95 | 22.170 | 22.170–22.170 | n/a |
| frame p99 | 23.050 | 23.050–23.050 | n/a |
| steady frame avg | 21.040 | 21.040–21.040 | n/a |
| steady frame p95 | 22.270 | 22.270–22.270 | n/a |
| steady frame p99 | 23.050 | 23.050–23.050 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.072 | 0.072–0.072 | n/a |
| frame split RENDER | 1.212 | 1.212–1.212 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 19.623 | 19.623–19.623 | n/a |
| input_to_present mean | 20.884 | 20.884–20.884 | n/a |
| input_to_present p99 | 22.827 | 22.827–22.827 | n/a |
| cursor_to_present mean | 15.494 | 15.494–15.494 | n/a |
| cursor_to_present p99 | 17.489 | 17.489–17.489 | n/a |
| frame_start_to_submit mean | 6.661 | 6.661–6.661 | n/a |
| frame_start_to_submit p99 | 7.452 | 7.452–7.452 | n/a |
| submit_to_present mean | 14.257 | 14.257–14.257 | n/a |
| submit_to_present p99 | 15.756 | 15.756–15.756 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 21.045 | 22.265 | 23.045 | 23.415 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.30 | 1.30–1.30 | 2 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | not measured | not measured | 0.1407 |

Render device counters: unsupported by this backend.
