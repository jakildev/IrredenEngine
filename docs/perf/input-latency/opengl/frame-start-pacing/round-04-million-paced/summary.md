| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 19.080 | 19.080–19.080 | n/a |
| frame p95 | 21.550 | 21.550–21.550 | n/a |
| frame p99 | 23.640 | 23.640–23.640 | n/a |
| steady frame avg | 18.890 | 18.890–18.890 | n/a |
| steady frame p95 | 21.350 | 21.350–21.350 | n/a |
| steady frame p99 | 23.640 | 23.640–23.640 | n/a |
| frame split INPUT | 0.007 | 0.007–0.007 | n/a |
| frame split UPDATE | 0.057 | 0.057–0.057 | n/a |
| frame split RENDER | 1.340 | 1.340–1.340 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 17.674 | 17.674–17.674 | n/a |
| input_to_present mean | 19.688 | 19.688–19.688 | n/a |
| input_to_present p99 | 24.925 | 24.925–24.925 | n/a |
| cursor_to_present mean | 19.604 | 19.604–19.604 | n/a |
| cursor_to_present p99 | 24.830 | 24.830–24.830 | n/a |
| frame_start_to_submit mean | 3.270 | 3.270–3.270 | n/a |
| frame_start_to_submit p99 | 5.107 | 5.107–5.107 | n/a |
| submit_to_present mean | 18.320 | 18.320–18.320 | n/a |
| submit_to_present p99 | 23.615 | 23.615–23.615 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 18.888 | 21.355 | 23.640 | 23.748 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.10 | 1.10–1.10 | 2 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 223 / 225 | 1 | 0.0661 |

Render device counters: unsupported by this backend.
