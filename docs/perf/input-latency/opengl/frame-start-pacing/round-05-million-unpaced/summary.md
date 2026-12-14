| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 18.620 | 18.620–18.620 | n/a |
| frame p95 | 22.740 | 22.740–22.740 | n/a |
| frame p99 | 24.410 | 24.410–24.410 | n/a |
| steady frame avg | 18.630 | 18.630–18.630 | n/a |
| steady frame p95 | 22.270 | 22.270–22.270 | n/a |
| steady frame p99 | 24.410 | 24.410–24.410 | n/a |
| frame split INPUT | 0.007 | 0.007–0.007 | n/a |
| frame split UPDATE | 0.062 | 0.062–0.062 | n/a |
| frame split RENDER | 1.515 | 1.515–1.515 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 17.038 | 17.038–17.038 | n/a |
| input_to_present mean | 37.356 | 37.356–37.356 | n/a |
| input_to_present p99 | 48.253 | 48.253–48.253 | n/a |
| cursor_to_present mean | 37.053 | 37.053–37.053 | n/a |
| cursor_to_present p99 | 43.865 | 43.865–43.865 | n/a |
| frame_start_to_submit mean | 1.637 | 1.637–1.637 | n/a |
| frame_start_to_submit p99 | 2.639 | 2.639–2.639 | n/a |
| submit_to_present mean | 35.529 | 35.529–35.529 | n/a |
| submit_to_present p99 | 42.104 | 42.104–42.104 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 18.631 | 22.270 | 24.414 | 24.568 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.10 | 1.10–1.10 | 2 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 223 / 225 | 1 | 0.493 |

Render device counters: unsupported by this backend.
