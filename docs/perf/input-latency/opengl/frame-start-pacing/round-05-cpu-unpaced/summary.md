| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 286.580 | 286.580–286.580 | n/a |
| frame p95 | 304.750 | 304.750–304.750 | n/a |
| frame p99 | 321.170 | 321.170–321.170 | n/a |
| steady frame avg | 286.390 | 286.390–286.390 | n/a |
| steady frame p95 | 304.750 | 304.750–304.750 | n/a |
| steady frame p99 | 316.210 | 316.210–316.210 | n/a |
| frame split INPUT | 0.024 | 0.024–0.024 | n/a |
| frame split UPDATE | 276.341 | 276.341–276.341 | n/a |
| frame split RENDER | 8.991 | 8.991–8.991 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 1.228 | 1.228–1.228 | n/a |
| input_to_present mean | 56.888 | 56.888–56.888 | n/a |
| input_to_present p99 | 85.469 | 85.469–85.469 | n/a |
| cursor_to_present mean | 22.242 | 22.242–22.242 | n/a |
| cursor_to_present p99 | 53.064 | 53.064–53.064 | n/a |
| frame_start_to_submit mean | 286.315 | 286.315–286.315 | n/a |
| frame_start_to_submit p99 | 316.171 | 316.171–316.171 | n/a |
| submit_to_present mean | 13.399 | 13.399–13.399 | n/a |
| submit_to_present p99 | 42.760 | 42.760–42.760 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 286.389 | 304.754 | 316.210 | 321.700 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 8.00 | 8.00–8.00 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | 0.4412 |

Render device counters: unsupported by this backend.
