| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 15.440 | 15.440–15.440 | n/a |
| frame p95 | 15.860 | 15.860–15.860 | n/a |
| frame p99 | 16.190 | 16.190–16.190 | n/a |
| steady frame avg | 15.410 | 15.410–15.410 | n/a |
| steady frame p95 | 15.750 | 15.750–15.750 | n/a |
| steady frame p99 | 16.000 | 16.000–16.000 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.047 | 0.047–0.047 | n/a |
| frame split RENDER | 1.121 | 1.121–1.121 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 14.269 | 14.269–14.269 | n/a |
| input_to_present mean | 21.400 | 21.400–21.400 | n/a |
| input_to_present p99 | 36.012 | 36.012–36.012 | n/a |
| cursor_to_present mean | 14.834 | 14.834–14.834 | n/a |
| cursor_to_present p99 | 15.845 | 15.845–15.845 | n/a |
| frame_start_to_submit mean | 6.512 | 6.512–6.512 | n/a |
| frame_start_to_submit p99 | 7.101 | 7.101–7.101 | n/a |
| submit_to_present mean | 13.723 | 13.723–13.723 | n/a |
| submit_to_present p99 | 14.682 | 14.682–14.682 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 15.408 | 15.748 | 16.004 | 17.105 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.90 | 0.90–0.90 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | not measured | not measured | 0.112 |

Render device counters: unsupported by this backend.
