| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 15.450 | 15.450–15.450 | n/a |
| frame p95 | 15.920 | 15.920–15.920 | n/a |
| frame p99 | 16.270 | 16.270–16.270 | n/a |
| steady frame avg | 15.480 | 15.480–15.480 | n/a |
| steady frame p95 | 15.930 | 15.930–15.930 | n/a |
| steady frame p99 | 16.270 | 16.270–16.270 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.056 | 0.056–0.056 | n/a |
| frame split RENDER | 1.230 | 1.230–1.230 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 14.160 | 14.160–14.160 | n/a |
| input_to_present mean | 21.551 | 21.551–21.551 | n/a |
| input_to_present p99 | 36.108 | 36.108–36.108 | n/a |
| cursor_to_present mean | 15.007 | 15.007–15.007 | n/a |
| cursor_to_present p99 | 16.005 | 16.005–16.005 | n/a |
| frame_start_to_submit mean | 6.704 | 6.704–6.704 | n/a |
| frame_start_to_submit p99 | 7.362 | 7.362–7.362 | n/a |
| submit_to_present mean | 13.745 | 13.745–13.745 | n/a |
| submit_to_present p99 | 14.818 | 14.818–14.818 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 15.480 | 15.927 | 16.268 | 17.277 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.90 | 0.90–0.90 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | not measured | not measured | 0.0428 |

Render device counters: unsupported by this backend.
