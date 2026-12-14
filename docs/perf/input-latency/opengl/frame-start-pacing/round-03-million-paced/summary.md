| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 18.700 | 18.700–18.700 | n/a |
| frame p95 | 20.610 | 20.610–20.610 | n/a |
| frame p99 | 21.830 | 21.830–21.830 | n/a |
| steady frame avg | 18.640 | 18.640–18.640 | n/a |
| steady frame p95 | 20.640 | 20.640–20.640 | n/a |
| steady frame p99 | 21.830 | 21.830–21.830 | n/a |
| frame split INPUT | 0.007 | 0.007–0.007 | n/a |
| frame split UPDATE | 0.058 | 0.058–0.058 | n/a |
| frame split RENDER | 1.354 | 1.354–1.354 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 17.278 | 17.278–17.278 | n/a |
| input_to_present mean | 19.325 | 19.325–19.325 | n/a |
| input_to_present p99 | 23.234 | 23.234–23.234 | n/a |
| cursor_to_present mean | 19.239 | 19.239–19.239 | n/a |
| cursor_to_present p99 | 23.152 | 23.152–23.152 | n/a |
| frame_start_to_submit mean | 2.912 | 2.912–2.912 | n/a |
| frame_start_to_submit p99 | 4.756 | 4.756–4.756 | n/a |
| submit_to_present mean | 17.946 | 17.946–17.946 | n/a |
| submit_to_present p99 | 21.782 | 21.782–21.782 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 18.641 | 20.638 | 21.826 | 23.022 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.10 | 1.10–1.10 | 2 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 223 / 225 | 1 | 0.5719 |

Render device counters: unsupported by this backend.
