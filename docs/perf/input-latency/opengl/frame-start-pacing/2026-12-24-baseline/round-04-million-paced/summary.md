| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 16.180 | 16.180–16.180 | n/a |
| frame p95 | 16.700 | 16.700–16.700 | n/a |
| frame p99 | 17.230 | 17.230–17.230 | n/a |
| steady frame avg | 16.150 | 16.150–16.150 | n/a |
| steady frame p95 | 16.680 | 16.680–16.680 | n/a |
| steady frame p99 | 17.230 | 17.230–17.230 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.043 | 0.043–0.043 | n/a |
| frame split RENDER | 1.212 | 1.212–1.212 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 14.929 | 14.929–14.929 | n/a |
| input_to_present mean | 16.754 | 16.754–16.754 | n/a |
| input_to_present p99 | 31.752 | 31.752–31.752 | n/a |
| cursor_to_present mean | 16.267 | 16.267–16.267 | n/a |
| cursor_to_present p99 | 18.738 | 18.738–18.738 | n/a |
| frame_start_to_submit mean | 1.718 | 1.718–1.718 | n/a |
| frame_start_to_submit p99 | 2.486 | 2.486–2.486 | n/a |
| submit_to_present mean | 15.052 | 15.052–15.052 | n/a |
| submit_to_present p99 | 17.496 | 17.496–17.496 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 16.154 | 16.679 | 17.228 | 18.296 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.00 | 1.00–1.00 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | not measured | not measured | 0.0803 |

Render device counters: unsupported by this backend.
