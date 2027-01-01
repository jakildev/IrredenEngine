| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 14.380 | 14.380–14.380 | n/a |
| frame p95 | 15.080 | 15.080–15.080 | n/a |
| frame p99 | 15.450 | 15.450–15.450 | n/a |
| steady frame avg | 14.360 | 14.360–14.360 | n/a |
| steady frame p95 | 15.070 | 15.070–15.070 | n/a |
| steady frame p99 | 15.450 | 15.450–15.450 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.049 | 0.049–0.049 | n/a |
| frame split RENDER | 1.084 | 1.084–1.084 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 13.246 | 13.246–13.246 | n/a |
| input_to_present mean | 30.584 | 30.584–30.584 | n/a |
| input_to_present p99 | 43.843 | 43.843–43.843 | n/a |
| cursor_to_present mean | 23.199 | 23.199–23.199 | n/a |
| cursor_to_present p99 | 25.255 | 25.255–25.255 | n/a |
| frame_start_to_submit mean | 6.480 | 6.480–6.480 | n/a |
| frame_start_to_submit p99 | 7.009 | 7.009–7.009 | n/a |
| submit_to_present mean | 22.132 | 22.132–22.132 | n/a |
| submit_to_present p99 | 24.192 | 24.192–24.192 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 14.356 | 15.066 | 15.449 | 16.653 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.90 | 0.90–0.90 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | not measured | not measured | 0.159 |

Render device counters: unsupported by this backend.
