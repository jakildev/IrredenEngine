| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 15.650 | 15.650–15.650 | n/a |
| frame p95 | 16.750 | 16.750–16.750 | n/a |
| frame p99 | 17.760 | 17.760–17.760 | n/a |
| steady frame avg | 15.630 | 15.630–15.630 | n/a |
| steady frame p95 | 16.650 | 16.650–16.650 | n/a |
| steady frame p99 | 17.760 | 17.760–17.760 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.059 | 0.059–0.059 | n/a |
| frame split RENDER | 1.345 | 1.345–1.345 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 14.251 | 14.251–14.251 | n/a |
| input_to_present mean | 32.053 | 32.053–32.053 | n/a |
| input_to_present p99 | 46.346 | 46.346–46.346 | n/a |
| cursor_to_present mean | 31.021 | 31.021–31.021 | n/a |
| cursor_to_present p99 | 33.601 | 33.601–33.601 | n/a |
| frame_start_to_submit mean | 1.477 | 1.477–1.477 | n/a |
| frame_start_to_submit p99 | 2.278 | 2.278–2.278 | n/a |
| submit_to_present mean | 29.682 | 29.682–29.682 | n/a |
| submit_to_present p99 | 32.224 | 32.224–32.224 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 15.630 | 16.650 | 17.762 | 18.690 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.90 | 0.90–0.90 | 2 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | not measured | not measured | 0.333 |

Render device counters: unsupported by this backend.
