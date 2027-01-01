| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 14.370 | 14.370–14.370 | n/a |
| frame p95 | 14.960 | 14.960–14.960 | n/a |
| frame p99 | 15.680 | 15.680–15.680 | n/a |
| steady frame avg | 14.340 | 14.340–14.340 | n/a |
| steady frame p95 | 14.850 | 14.850–14.850 | n/a |
| steady frame p99 | 15.590 | 15.590–15.590 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.049 | 0.049–0.049 | n/a |
| frame split RENDER | 1.108 | 1.108–1.108 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 13.210 | 13.210–13.210 | n/a |
| input_to_present mean | 30.547 | 30.547–30.547 | n/a |
| input_to_present p99 | 43.050 | 43.050–43.050 | n/a |
| cursor_to_present mean | 23.153 | 23.153–23.153 | n/a |
| cursor_to_present p99 | 24.918 | 24.918–24.918 | n/a |
| frame_start_to_submit mean | 6.570 | 6.570–6.570 | n/a |
| frame_start_to_submit p99 | 7.726 | 7.726–7.726 | n/a |
| submit_to_present mean | 22.007 | 22.007–22.007 | n/a |
| submit_to_present p99 | 23.728 | 23.728–23.728 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 14.340 | 14.845 | 15.588 | 15.827 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.90 | 0.90–0.90 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | not measured | not measured | 0.2576 |

Render device counters: unsupported by this backend.
