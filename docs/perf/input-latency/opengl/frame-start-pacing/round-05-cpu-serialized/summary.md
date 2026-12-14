| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 300.890 | 300.890–300.890 | n/a |
| frame p95 | 326.870 | 326.870–326.870 | n/a |
| frame p99 | 350.110 | 350.110–350.110 | n/a |
| steady frame avg | 301.100 | 301.100–301.100 | n/a |
| steady frame p95 | 326.870 | 326.870–326.870 | n/a |
| steady frame p99 | 348.630 | 348.630–348.630 | n/a |
| frame split INPUT | 0.028 | 0.028–0.028 | n/a |
| frame split UPDATE | 278.165 | 278.165–278.165 | n/a |
| frame split RENDER | 8.975 | 8.975–8.975 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 13.724 | 13.724–13.724 | n/a |
| input_to_present mean | 56.261 | 56.261–56.261 | n/a |
| input_to_present p99 | 84.577 | 84.577–84.577 | n/a |
| cursor_to_present mean | 21.337 | 21.337–21.337 | n/a |
| cursor_to_present p99 | 51.861 | 51.861–51.861 | n/a |
| frame_start_to_submit mean | 288.489 | 288.489–288.489 | n/a |
| frame_start_to_submit p99 | 335.760 | 335.760–335.760 | n/a |
| submit_to_present mean | 12.502 | 12.502–12.502 | n/a |
| submit_to_present p99 | 41.024 | 41.024–41.024 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 301.099 | 326.870 | 348.628 | 353.015 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 8.00 | 8.00–8.00 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | 0.9598 |

Render device counters: unsupported by this backend.
