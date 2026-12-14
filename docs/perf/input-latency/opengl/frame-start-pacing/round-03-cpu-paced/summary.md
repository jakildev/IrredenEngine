| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 287.020 | 287.020–287.020 | n/a |
| frame p95 | 306.420 | 306.420–306.420 | n/a |
| frame p99 | 316.640 | 316.640–316.640 | n/a |
| steady frame avg | 286.010 | 286.010–286.010 | n/a |
| steady frame p95 | 304.690 | 304.690–304.690 | n/a |
| steady frame p99 | 314.500 | 314.500–314.500 | n/a |
| frame split INPUT | 0.024 | 0.024–0.024 | n/a |
| frame split UPDATE | 276.971 | 276.971–276.971 | n/a |
| frame split RENDER | 8.817 | 8.817–8.817 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 1.208 | 1.208–1.208 | n/a |
| input_to_present mean | 58.351 | 58.351–58.351 | n/a |
| input_to_present p99 | 84.381 | 84.381–84.381 | n/a |
| cursor_to_present mean | 23.892 | 23.892–23.892 | n/a |
| cursor_to_present p99 | 48.861 | 48.861–48.861 | n/a |
| frame_start_to_submit mean | 285.961 | 285.961–285.961 | n/a |
| frame_start_to_submit p99 | 314.459 | 314.459–314.459 | n/a |
| submit_to_present mean | 15.287 | 15.287–15.287 | n/a |
| submit_to_present p99 | 40.998 | 40.998–40.998 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 286.013 | 304.685 | 314.501 | 316.645 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 8.00 | 8.00–8.00 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | 1.5009 |

Render device counters: unsupported by this backend.
