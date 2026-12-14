| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 17.970 | 17.970–17.970 | n/a |
| frame p95 | 21.080 | 21.080–21.080 | n/a |
| frame p99 | 21.840 | 21.840–21.840 | n/a |
| steady frame avg | 18.040 | 18.040–18.040 | n/a |
| steady frame p95 | 21.090 | 21.090–21.090 | n/a |
| steady frame p99 | 21.590 | 21.590–21.590 | n/a |
| frame split INPUT | 0.007 | 0.007–0.007 | n/a |
| frame split UPDATE | 0.059 | 0.059–0.059 | n/a |
| frame split RENDER | 1.512 | 1.512–1.512 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 16.392 | 16.392–16.392 | n/a |
| input_to_present mean | 36.063 | 36.063–36.063 | n/a |
| input_to_present p99 | 40.910 | 40.910–40.910 | n/a |
| cursor_to_present mean | 35.895 | 35.895–35.895 | n/a |
| cursor_to_present p99 | 39.756 | 39.756–39.756 | n/a |
| frame_start_to_submit mean | 1.653 | 1.653–1.653 | n/a |
| frame_start_to_submit p99 | 2.555 | 2.555–2.555 | n/a |
| submit_to_present mean | 34.350 | 34.350–34.350 | n/a |
| submit_to_present p99 | 38.217 | 38.217–38.217 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 18.043 | 21.087 | 21.586 | 22.101 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.10 | 1.10–1.10 | 2 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 223 / 225 | 1 | 0.0643 |

Render device counters: unsupported by this backend.
