| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 18.680 | 18.680–18.680 | n/a |
| frame p95 | 20.700 | 20.700–20.700 | n/a |
| frame p99 | 21.880 | 21.880–21.880 | n/a |
| steady frame avg | 18.600 | 18.600–18.600 | n/a |
| steady frame p95 | 20.630 | 20.630–20.630 | n/a |
| steady frame p99 | 21.810 | 21.810–21.810 | n/a |
| frame split INPUT | 0.008 | 0.008–0.008 | n/a |
| frame split UPDATE | 0.066 | 0.066–0.066 | n/a |
| frame split RENDER | 1.402 | 1.402–1.402 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 17.202 | 17.202–17.202 | n/a |
| input_to_present mean | 19.333 | 19.333–19.333 | n/a |
| input_to_present p99 | 22.949 | 22.949–22.949 | n/a |
| cursor_to_present mean | 19.237 | 19.237–19.237 | n/a |
| cursor_to_present p99 | 22.868 | 22.868–22.868 | n/a |
| frame_start_to_submit mean | 3.095 | 3.095–3.095 | n/a |
| frame_start_to_submit p99 | 4.853 | 4.853–4.853 | n/a |
| submit_to_present mean | 17.875 | 17.875–17.875 | n/a |
| submit_to_present p99 | 21.831 | 21.831–21.831 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 18.602 | 20.635 | 21.812 | 22.098 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.10 | 1.10–1.10 | 2 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 223 / 225 | 1 | 0.0571 |

Render device counters: unsupported by this backend.
