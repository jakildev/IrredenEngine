| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 15.310 | 15.310–15.310 | n/a |
| frame p95 | 15.930 | 15.930–15.930 | n/a |
| frame p99 | 16.380 | 16.380–16.380 | n/a |
| steady frame avg | 15.290 | 15.290–15.290 | n/a |
| steady frame p95 | 15.890 | 15.890–15.890 | n/a |
| steady frame p99 | 16.380 | 16.380–16.380 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.049 | 0.049–0.049 | n/a |
| frame split RENDER | 1.110 | 1.110–1.110 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 14.154 | 14.154–14.154 | n/a |
| input_to_present mean | 21.364 | 21.364–21.364 | n/a |
| input_to_present p99 | 35.855 | 35.855–35.855 | n/a |
| cursor_to_present mean | 14.733 | 14.733–14.733 | n/a |
| cursor_to_present p99 | 15.791 | 15.791–15.791 | n/a |
| frame_start_to_submit mean | 6.534 | 6.534–6.534 | n/a |
| frame_start_to_submit p99 | 7.614 | 7.614–7.614 | n/a |
| submit_to_present mean | 13.609 | 13.609–13.609 | n/a |
| submit_to_present p99 | 14.718 | 14.718–14.718 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 15.288 | 15.887 | 16.380 | 16.944 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.90 | 0.90–0.90 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | not measured | not measured | 0.1481 |

Render device counters: unsupported by this backend.
