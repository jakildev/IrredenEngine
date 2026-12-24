| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 15.630 | 15.630–15.630 | n/a |
| frame p95 | 16.700 | 16.700–16.700 | n/a |
| frame p99 | 17.450 | 17.450–17.450 | n/a |
| steady frame avg | 15.610 | 15.610–15.610 | n/a |
| steady frame p95 | 16.700 | 16.700–16.700 | n/a |
| steady frame p99 | 17.340 | 17.340–17.340 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.051 | 0.051–0.051 | n/a |
| frame split RENDER | 1.392 | 1.392–1.392 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 14.188 | 14.188–14.188 | n/a |
| input_to_present mean | 32.026 | 32.026–32.026 | n/a |
| input_to_present p99 | 46.351 | 46.351–46.351 | n/a |
| cursor_to_present mean | 30.999 | 30.999–30.999 | n/a |
| cursor_to_present p99 | 32.938 | 32.938–32.938 | n/a |
| frame_start_to_submit mean | 1.588 | 1.588–1.588 | n/a |
| frame_start_to_submit p99 | 2.420 | 2.420–2.420 | n/a |
| submit_to_present mean | 29.545 | 29.545–29.545 | n/a |
| submit_to_present p99 | 31.542 | 31.542–31.542 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 15.614 | 16.703 | 17.337 | 17.455 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.90 | 0.90–0.90 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | not measured | not measured | 0.0786 |

Render device counters: unsupported by this backend.
