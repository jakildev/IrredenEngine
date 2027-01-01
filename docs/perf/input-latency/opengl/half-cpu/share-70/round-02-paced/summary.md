| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 16.570 | 16.570–16.570 | n/a |
| frame p95 | 17.440 | 17.440–17.440 | n/a |
| frame p99 | 17.920 | 17.920–17.920 | n/a |
| steady frame avg | 16.500 | 16.500–16.500 | n/a |
| steady frame p95 | 17.370 | 17.370–17.370 | n/a |
| steady frame p99 | 17.730 | 17.730–17.730 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.069 | 0.069–0.069 | n/a |
| frame split RENDER | 1.483 | 1.483–1.483 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 15.014 | 15.014–15.014 | n/a |
| input_to_present mean | 21.685 | 21.685–21.685 | n/a |
| input_to_present p99 | 36.168 | 36.168–36.168 | n/a |
| cursor_to_present mean | 15.944 | 15.944–15.944 | n/a |
| cursor_to_present p99 | 18.084 | 18.084–18.084 | n/a |
| frame_start_to_submit mean | 6.985 | 6.985–6.985 | n/a |
| frame_start_to_submit p99 | 7.842 | 7.842–7.842 | n/a |
| submit_to_present mean | 14.430 | 14.430–14.430 | n/a |
| submit_to_present p99 | 16.598 | 16.598–16.598 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 16.504 | 17.369 | 17.727 | 18.687 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.00 | 1.00–1.00 | 2 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | not measured | not measured | 0.082 |

Render device counters: unsupported by this backend.
