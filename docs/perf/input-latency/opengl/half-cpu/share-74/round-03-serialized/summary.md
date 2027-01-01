| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 20.040 | 20.040–20.040 | n/a |
| frame p95 | 20.680 | 20.680–20.680 | n/a |
| frame p99 | 21.340 | 21.340–21.340 | n/a |
| steady frame avg | 20.020 | 20.020–20.020 | n/a |
| steady frame p95 | 20.600 | 20.600–20.600 | n/a |
| steady frame p99 | 20.920 | 20.920–20.920 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.065 | 0.065–0.065 | n/a |
| frame split RENDER | 1.136 | 1.136–1.136 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 18.843 | 18.843–18.843 | n/a |
| input_to_present mean | 19.884 | 19.884–19.884 | n/a |
| input_to_present p99 | 20.740 | 20.740–20.740 | n/a |
| cursor_to_present mean | 14.502 | 14.502–14.502 | n/a |
| cursor_to_present p99 | 15.371 | 15.371–15.371 | n/a |
| frame_start_to_submit mean | 6.568 | 6.568–6.568 | n/a |
| frame_start_to_submit p99 | 7.513 | 7.513–7.513 | n/a |
| submit_to_present mean | 13.341 | 13.341–13.341 | n/a |
| submit_to_present p99 | 14.305 | 14.305–14.305 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 20.020 | 20.600 | 20.916 | 21.337 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.20 | 1.20–1.20 | 2 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | not measured | not measured | 0.1474 |

Render device counters: unsupported by this backend.
