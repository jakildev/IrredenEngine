| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 286.750 | 286.750–286.750 | n/a |
| frame p95 | 304.100 | 304.100–304.100 | n/a |
| frame p99 | 313.670 | 313.670–313.670 | n/a |
| steady frame avg | 286.200 | 286.200–286.200 | n/a |
| steady frame p95 | 302.230 | 302.230–302.230 | n/a |
| steady frame p99 | 308.680 | 308.680–308.680 | n/a |
| frame split INPUT | 0.023 | 0.023–0.023 | n/a |
| frame split UPDATE | 276.523 | 276.523–276.523 | n/a |
| frame split RENDER | 8.988 | 8.988–8.988 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 1.217 | 1.217–1.217 | n/a |
| input_to_present mean | 59.310 | 59.310–59.310 | n/a |
| input_to_present p99 | 86.123 | 86.123–86.123 | n/a |
| cursor_to_present mean | 24.709 | 24.709–24.709 | n/a |
| cursor_to_present p99 | 49.753 | 49.753–49.753 | n/a |
| frame_start_to_submit mean | 286.163 | 286.163–286.163 | n/a |
| frame_start_to_submit p99 | 308.648 | 308.648–308.648 | n/a |
| submit_to_present mean | 15.949 | 15.949–15.949 | n/a |
| submit_to_present p99 | 41.983 | 41.983–41.983 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 286.202 | 302.228 | 308.685 | 326.442 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 8.00 | 8.00–8.00 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | 0.0941 |

Render device counters: unsupported by this backend.
