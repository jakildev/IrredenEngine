| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 286.420 | 286.420–286.420 | n/a |
| frame p95 | 308.710 | 308.710–308.710 | n/a |
| frame p99 | 327.420 | 327.420–327.420 | n/a |
| steady frame avg | 285.810 | 285.810–285.810 | n/a |
| steady frame p95 | 306.880 | 306.880–306.880 | n/a |
| steady frame p99 | 324.430 | 324.430–324.430 | n/a |
| frame split INPUT | 0.023 | 0.023–0.023 | n/a |
| frame split UPDATE | 276.315 | 276.315–276.315 | n/a |
| frame split RENDER | 8.949 | 8.949–8.949 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 1.129 | 1.129–1.129 | n/a |
| input_to_present mean | 58.420 | 58.420–58.420 | n/a |
| input_to_present p99 | 82.056 | 82.056–82.056 | n/a |
| cursor_to_present mean | 23.752 | 23.752–23.752 | n/a |
| cursor_to_present p99 | 46.956 | 46.956–46.956 | n/a |
| frame_start_to_submit mean | 285.830 | 285.830–285.830 | n/a |
| frame_start_to_submit p99 | 324.353 | 324.353–324.353 | n/a |
| submit_to_present mean | 14.931 | 14.931–14.931 | n/a |
| submit_to_present p99 | 35.872 | 35.872–35.872 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 285.807 | 306.875 | 324.431 | 333.044 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 8.00 | 8.00–8.00 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | 0.5194 |

Render device counters: unsupported by this backend.
