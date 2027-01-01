| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 20.090 | 20.090–20.090 | n/a |
| frame p95 | 20.660 | 20.660–20.660 | n/a |
| frame p99 | 20.880 | 20.880–20.880 | n/a |
| steady frame avg | 20.090 | 20.090–20.090 | n/a |
| steady frame p95 | 20.630 | 20.630–20.630 | n/a |
| steady frame p99 | 20.880 | 20.880–20.880 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.067 | 0.067–0.067 | n/a |
| frame split RENDER | 1.161 | 1.161–1.161 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 18.867 | 18.867–18.867 | n/a |
| input_to_present mean | 19.948 | 19.948–19.948 | n/a |
| input_to_present p99 | 20.739 | 20.739–20.739 | n/a |
| cursor_to_present mean | 14.564 | 14.564–14.564 | n/a |
| cursor_to_present p99 | 15.351 | 15.351–15.351 | n/a |
| frame_start_to_submit mean | 6.586 | 6.586–6.586 | n/a |
| frame_start_to_submit p99 | 7.206 | 7.206–7.206 | n/a |
| submit_to_present mean | 13.389 | 13.389–13.389 | n/a |
| submit_to_present p99 | 14.250 | 14.250–14.250 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 20.087 | 20.634 | 20.884 | 21.466 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.20 | 1.20–1.20 | 2 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | not measured | not measured | 0.0816 |

Render device counters: unsupported by this backend.
