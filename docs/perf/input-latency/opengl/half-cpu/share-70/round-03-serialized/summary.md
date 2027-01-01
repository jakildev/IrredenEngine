| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 21.060 | 21.060–21.060 | n/a |
| frame p95 | 22.010 | 22.010–22.010 | n/a |
| frame p99 | 22.280 | 22.280–22.280 | n/a |
| steady frame avg | 21.010 | 21.010–21.010 | n/a |
| steady frame p95 | 21.990 | 21.990–21.990 | n/a |
| steady frame p99 | 22.280 | 22.280–22.280 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.073 | 0.073–0.073 | n/a |
| frame split RENDER | 1.242 | 1.242–1.242 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 19.748 | 19.748–19.748 | n/a |
| input_to_present mean | 20.853 | 20.853–20.853 | n/a |
| input_to_present p99 | 22.022 | 22.022–22.022 | n/a |
| cursor_to_present mean | 15.463 | 15.463–15.463 | n/a |
| cursor_to_present p99 | 16.614 | 16.614–16.614 | n/a |
| frame_start_to_submit mean | 6.690 | 6.690–6.690 | n/a |
| frame_start_to_submit p99 | 7.425 | 7.425–7.425 | n/a |
| submit_to_present mean | 14.199 | 14.199–14.199 | n/a |
| submit_to_present p99 | 15.375 | 15.375–15.375 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 21.015 | 21.994 | 22.277 | 23.120 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.30 | 1.30–1.30 | 2 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | not measured | not measured | 0.0777 |

Render device counters: unsupported by this backend.
