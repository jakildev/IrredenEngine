| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 18.940 | 18.940–18.940 | n/a |
| frame p95 | 22.080 | 22.080–22.080 | n/a |
| frame p99 | 22.970 | 22.970–22.970 | n/a |
| steady frame avg | 18.960 | 18.960–18.960 | n/a |
| steady frame p95 | 21.960 | 21.960–21.960 | n/a |
| steady frame p99 | 22.590 | 22.590–22.590 | n/a |
| frame split INPUT | 0.007 | 0.007–0.007 | n/a |
| frame split UPDATE | 0.063 | 0.063–0.063 | n/a |
| frame split RENDER | 1.577 | 1.577–1.577 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 17.294 | 17.294–17.294 | n/a |
| input_to_present mean | 18.840 | 18.840–18.840 | n/a |
| input_to_present p99 | 22.403 | 22.403–22.403 | n/a |
| cursor_to_present mean | 18.744 | 18.744–18.744 | n/a |
| cursor_to_present p99 | 22.323 | 22.323–22.323 | n/a |
| frame_start_to_submit mean | 1.713 | 1.713–1.713 | n/a |
| frame_start_to_submit p99 | 2.527 | 2.527–2.527 | n/a |
| submit_to_present mean | 17.146 | 17.146–17.146 | n/a |
| submit_to_present p99 | 21.008 | 21.008–21.008 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 18.960 | 21.962 | 22.592 | 23.151 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.10 | 1.10–1.10 | 2 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 224 / 225 | 0 | 0.0588 |

Render device counters: unsupported by this backend.
