| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 21.020 | 21.020–21.020 | n/a |
| frame p95 | 22.130 | 22.130–22.130 | n/a |
| frame p99 | 23.380 | 23.380–23.380 | n/a |
| steady frame avg | 21.040 | 21.040–21.040 | n/a |
| steady frame p95 | 22.080 | 22.080–22.080 | n/a |
| steady frame p99 | 23.380 | 23.380–23.380 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.073 | 0.073–0.073 | n/a |
| frame split RENDER | 1.219 | 1.219–1.219 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 19.730 | 19.730–19.730 | n/a |
| input_to_present mean | 20.873 | 20.873–20.873 | n/a |
| input_to_present p99 | 23.124 | 23.124–23.124 | n/a |
| cursor_to_present mean | 15.483 | 15.483–15.483 | n/a |
| cursor_to_present p99 | 17.721 | 17.721–17.721 | n/a |
| frame_start_to_submit mean | 6.672 | 6.672–6.672 | n/a |
| frame_start_to_submit p99 | 7.413 | 7.413–7.413 | n/a |
| submit_to_present mean | 14.241 | 14.241–14.241 | n/a |
| submit_to_present p99 | 16.135 | 16.135–16.135 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 21.039 | 22.080 | 23.383 | 26.152 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.30 | 1.30–1.30 | 2 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | not measured | not measured | 0.0974 |

Render device counters: unsupported by this backend.
