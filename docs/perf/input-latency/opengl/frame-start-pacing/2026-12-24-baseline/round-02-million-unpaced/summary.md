| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 15.760 | 15.760–15.760 | n/a |
| frame p95 | 16.850 | 16.850–16.850 | n/a |
| frame p99 | 17.650 | 17.650–17.650 | n/a |
| steady frame avg | 15.760 | 15.760–15.760 | n/a |
| steady frame p95 | 16.770 | 16.770–16.770 | n/a |
| steady frame p99 | 17.650 | 17.650–17.650 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.050 | 0.050–0.050 | n/a |
| frame split RENDER | 1.370 | 1.370–1.370 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 14.336 | 14.336–14.336 | n/a |
| input_to_present mean | 32.237 | 32.237–32.237 | n/a |
| input_to_present p99 | 46.769 | 46.769–46.769 | n/a |
| cursor_to_present mean | 31.281 | 31.281–31.281 | n/a |
| cursor_to_present p99 | 33.865 | 33.865–33.865 | n/a |
| frame_start_to_submit mean | 1.533 | 1.533–1.533 | n/a |
| frame_start_to_submit p99 | 2.193 | 2.193–2.193 | n/a |
| submit_to_present mean | 29.876 | 29.876–29.876 | n/a |
| submit_to_present p99 | 32.546 | 32.546–32.546 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 15.758 | 16.774 | 17.648 | 18.274 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.90 | 0.90–0.90 | 2 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | not measured | not measured | 0.6707 |

Render device counters: unsupported by this backend.
