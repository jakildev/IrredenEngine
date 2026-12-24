| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 15.660 | 15.660–15.660 | n/a |
| frame p95 | 16.730 | 16.730–16.730 | n/a |
| frame p99 | 17.450 | 17.450–17.450 | n/a |
| steady frame avg | 15.630 | 15.630–15.630 | n/a |
| steady frame p95 | 16.670 | 16.670–16.670 | n/a |
| steady frame p99 | 17.350 | 17.350–17.350 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.059 | 0.059–0.059 | n/a |
| frame split RENDER | 1.514 | 1.514–1.514 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 14.091 | 14.091–14.091 | n/a |
| input_to_present mean | 32.093 | 32.093–32.093 | n/a |
| input_to_present p99 | 46.307 | 46.307–46.307 | n/a |
| cursor_to_present mean | 30.986 | 30.986–30.986 | n/a |
| cursor_to_present p99 | 32.920 | 32.920–32.920 | n/a |
| frame_start_to_submit mean | 1.682 | 1.682–1.682 | n/a |
| frame_start_to_submit p99 | 2.452 | 2.452–2.452 | n/a |
| submit_to_present mean | 29.454 | 29.454–29.454 | n/a |
| submit_to_present p99 | 31.406 | 31.406–31.406 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 15.625 | 16.665 | 17.350 | 17.468 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.90 | 0.90–0.90 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | not measured | not measured | 0.0835 |

Render device counters: unsupported by this backend.
