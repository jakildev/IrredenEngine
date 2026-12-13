| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 19.150 | 19.150–19.150 | n/a |
| frame p95 | 22.060 | 22.060–22.060 | n/a |
| frame p99 | 23.300 | 23.300–23.300 | n/a |
| steady frame avg | 19.040 | 19.040–19.040 | n/a |
| steady frame p95 | 21.850 | 21.850–21.850 | n/a |
| steady frame p99 | 22.710 | 22.710–22.710 | n/a |
| frame split INPUT | 0.007 | 0.007–0.007 | n/a |
| frame split UPDATE | 0.070 | 0.070–0.070 | n/a |
| frame split RENDER | 1.537 | 1.537–1.537 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 17.540 | 17.540–17.540 | n/a |
| input_to_present mean | 18.932 | 18.932–18.932 | n/a |
| input_to_present p99 | 22.471 | 22.471–22.471 | n/a |
| cursor_to_present mean | 18.834 | 18.834–18.834 | n/a |
| cursor_to_present p99 | 22.413 | 22.413–22.413 | n/a |
| frame_start_to_submit mean | 1.648 | 1.648–1.648 | n/a |
| frame_start_to_submit p99 | 2.518 | 2.518–2.518 | n/a |
| submit_to_present mean | 17.303 | 17.303–17.303 | n/a |
| submit_to_present p99 | 20.782 | 20.782–20.782 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 19.045 | 21.849 | 22.714 | 23.527 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.20 | 1.20–1.20 | 2 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 224 / 225 | 0 | 0.0611 |

Render device counters: unsupported by this backend.
