| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 16.400 | 16.400–16.400 | n/a |
| frame p95 | 17.200 | 17.200–17.200 | n/a |
| frame p99 | 17.470 | 17.470–17.470 | n/a |
| steady frame avg | 16.510 | 16.510–16.510 | n/a |
| steady frame p95 | 17.240 | 17.240–17.240 | n/a |
| steady frame p99 | 17.470 | 17.470–17.470 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.060 | 0.060–0.060 | n/a |
| frame split RENDER | 1.298 | 1.298–1.298 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 15.045 | 15.045–15.045 | n/a |
| input_to_present mean | 21.437 | 21.437–21.437 | n/a |
| input_to_present p99 | 36.847 | 36.847–36.847 | n/a |
| cursor_to_present mean | 15.781 | 15.781–15.781 | n/a |
| cursor_to_present p99 | 17.606 | 17.606–17.606 | n/a |
| frame_start_to_submit mean | 6.741 | 6.741–6.741 | n/a |
| frame_start_to_submit p99 | 7.428 | 7.428–7.428 | n/a |
| submit_to_present mean | 14.486 | 14.486–14.486 | n/a |
| submit_to_present p99 | 16.025 | 16.025–16.025 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 16.508 | 17.237 | 17.468 | 18.670 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.00 | 1.00–1.00 | 2 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | not measured | not measured | 0.1458 |

Render device counters: unsupported by this backend.
