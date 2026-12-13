| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 18.530 | 18.530–18.530 | n/a |
| frame p95 | 20.460 | 20.460–20.460 | n/a |
| frame p99 | 21.280 | 21.280–21.280 | n/a |
| steady frame avg | 18.590 | 18.590–18.590 | n/a |
| steady frame p95 | 20.580 | 20.580–20.580 | n/a |
| steady frame p99 | 21.280 | 21.280–21.280 | n/a |
| frame split INPUT | 0.006 | 0.006–0.006 | n/a |
| frame split UPDATE | 0.055 | 0.055–0.055 | n/a |
| frame split RENDER | 1.367 | 1.367–1.367 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 17.101 | 17.101–17.101 | n/a |
| input_to_present mean | 19.300 | 19.300–19.300 | n/a |
| input_to_present p99 | 22.632 | 22.632–22.632 | n/a |
| cursor_to_present mean | 19.214 | 19.214–19.214 | n/a |
| cursor_to_present p99 | 22.533 | 22.533–22.533 | n/a |
| frame_start_to_submit mean | 3.003 | 3.003–3.003 | n/a |
| frame_start_to_submit p99 | 4.840 | 4.840–4.840 | n/a |
| submit_to_present mean | 17.878 | 17.878–17.878 | n/a |
| submit_to_present p99 | 21.261 | 21.261–21.261 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 18.592 | 20.576 | 21.275 | 22.427 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.10 | 1.10–1.10 | 2 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 223 / 225 | 1 | 0.1759 |

Render device counters: unsupported by this backend.
