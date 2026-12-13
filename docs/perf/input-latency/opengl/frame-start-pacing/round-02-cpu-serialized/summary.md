| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 298.900 | 298.900–298.900 | n/a |
| frame p95 | 324.230 | 324.230–324.230 | n/a |
| frame p99 | 331.460 | 331.460–331.460 | n/a |
| steady frame avg | 298.830 | 298.830–298.830 | n/a |
| steady frame p95 | 324.190 | 324.190–324.190 | n/a |
| steady frame p99 | 330.890 | 330.890–330.890 | n/a |
| frame split INPUT | 0.027 | 0.027–0.027 | n/a |
| frame split UPDATE | 274.791 | 274.791–274.791 | n/a |
| frame split RENDER | 8.875 | 8.875–8.875 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 15.206 | 15.206–15.206 | n/a |
| input_to_present mean | 57.787 | 57.787–57.787 | n/a |
| input_to_present p99 | 81.954 | 81.954–81.954 | n/a |
| cursor_to_present mean | 23.395 | 23.395–23.395 | n/a |
| cursor_to_present p99 | 47.090 | 47.090–47.090 | n/a |
| frame_start_to_submit mean | 284.005 | 284.005–284.005 | n/a |
| frame_start_to_submit p99 | 320.627 | 320.627–320.627 | n/a |
| submit_to_present mean | 14.716 | 14.716–14.716 | n/a |
| submit_to_present p99 | 39.522 | 39.522–39.522 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 298.833 | 324.188 | 330.888 | 331.828 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 8.00 | 8.00–8.00 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | 0.114 |

Render device counters: unsupported by this backend.
