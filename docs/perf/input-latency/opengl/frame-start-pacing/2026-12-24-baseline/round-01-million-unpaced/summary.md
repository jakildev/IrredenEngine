| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 15.700 | 15.700–15.700 | n/a |
| frame p95 | 16.700 | 16.700–16.700 | n/a |
| frame p99 | 17.230 | 17.230–17.230 | n/a |
| steady frame avg | 15.720 | 15.720–15.720 | n/a |
| steady frame p95 | 16.660 | 16.660–16.660 | n/a |
| steady frame p99 | 17.150 | 17.150–17.150 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.045 | 0.045–0.045 | n/a |
| frame split RENDER | 1.290 | 1.290–1.290 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 14.368 | 14.368–14.368 | n/a |
| input_to_present mean | 32.240 | 32.240–32.240 | n/a |
| input_to_present p99 | 47.352 | 47.352–47.352 | n/a |
| cursor_to_present mean | 31.218 | 31.218–31.218 | n/a |
| cursor_to_present p99 | 32.918 | 32.918–32.918 | n/a |
| frame_start_to_submit mean | 1.435 | 1.435–1.435 | n/a |
| frame_start_to_submit p99 | 2.170 | 2.170–2.170 | n/a |
| submit_to_present mean | 29.905 | 29.905–29.905 | n/a |
| submit_to_present p99 | 31.625 | 31.625–31.625 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 15.715 | 16.664 | 17.146 | 17.247 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.90 | 0.90–0.90 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | not measured | not measured | 0.0683 |

Render device counters: unsupported by this backend.
