| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 19.000 | 19.000–19.000 | n/a |
| frame p95 | 21.910 | 21.910–21.910 | n/a |
| frame p99 | 23.510 | 23.510–23.510 | n/a |
| steady frame avg | 18.960 | 18.960–18.960 | n/a |
| steady frame p95 | 21.820 | 21.820–21.820 | n/a |
| steady frame p99 | 22.990 | 22.990–22.990 | n/a |
| frame split INPUT | 0.007 | 0.007–0.007 | n/a |
| frame split UPDATE | 0.063 | 0.063–0.063 | n/a |
| frame split RENDER | 1.520 | 1.520–1.520 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 17.407 | 17.407–17.407 | n/a |
| input_to_present mean | 18.856 | 18.856–18.856 | n/a |
| input_to_present p99 | 22.843 | 22.843–22.843 | n/a |
| cursor_to_present mean | 18.764 | 18.764–18.764 | n/a |
| cursor_to_present p99 | 22.709 | 22.709–22.709 | n/a |
| frame_start_to_submit mean | 1.639 | 1.639–1.639 | n/a |
| frame_start_to_submit p99 | 2.562 | 2.562–2.562 | n/a |
| submit_to_present mean | 17.234 | 17.234–17.234 | n/a |
| submit_to_present p99 | 20.793 | 20.793–20.793 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 18.963 | 21.816 | 22.986 | 23.506 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.10 | 1.10–1.10 | 2 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 224 / 225 | 0 | 0.0627 |

Render device counters: unsupported by this backend.
