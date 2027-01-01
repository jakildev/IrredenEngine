| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 20.960 | 20.960–20.960 | n/a |
| frame p95 | 21.940 | 21.940–21.940 | n/a |
| frame p99 | 22.420 | 22.420–22.420 | n/a |
| steady frame avg | 20.950 | 20.950–20.950 | n/a |
| steady frame p95 | 21.940 | 21.940–21.940 | n/a |
| steady frame p99 | 22.380 | 22.380–22.380 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.072 | 0.072–0.072 | n/a |
| frame split RENDER | 1.209 | 1.209–1.209 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 19.680 | 19.680–19.680 | n/a |
| input_to_present mean | 20.791 | 20.791–20.791 | n/a |
| input_to_present p99 | 22.228 | 22.228–22.228 | n/a |
| cursor_to_present mean | 15.402 | 15.402–15.402 | n/a |
| cursor_to_present p99 | 16.822 | 16.822–16.822 | n/a |
| frame_start_to_submit mean | 6.640 | 6.640–6.640 | n/a |
| frame_start_to_submit p99 | 7.541 | 7.541–7.541 | n/a |
| submit_to_present mean | 14.186 | 14.186–14.186 | n/a |
| submit_to_present p99 | 15.421 | 15.421–15.421 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 20.947 | 21.937 | 22.377 | 23.011 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.30 | 1.30–1.30 | 2 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | not measured | not measured | 0.1006 |

Render device counters: unsupported by this backend.
