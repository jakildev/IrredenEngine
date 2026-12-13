| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 300.990 | 300.990–300.990 | n/a |
| frame p95 | 322.720 | 322.720–322.720 | n/a |
| frame p99 | 337.940 | 337.940–337.940 | n/a |
| steady frame avg | 300.460 | 300.460–300.460 | n/a |
| steady frame p95 | 321.850 | 321.850–321.850 | n/a |
| steady frame p99 | 331.690 | 331.690–331.690 | n/a |
| frame split INPUT | 0.027 | 0.027–0.027 | n/a |
| frame split UPDATE | 276.189 | 276.189–276.189 | n/a |
| frame split RENDER | 8.869 | 8.869–8.869 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 15.905 | 15.905–15.905 | n/a |
| input_to_present mean | 57.599 | 57.599–57.599 | n/a |
| input_to_present p99 | 81.103 | 81.103–81.103 | n/a |
| cursor_to_present mean | 23.058 | 23.058–23.058 | n/a |
| cursor_to_present p99 | 46.120 | 46.120–46.120 | n/a |
| frame_start_to_submit mean | 285.956 | 285.956–285.956 | n/a |
| frame_start_to_submit p99 | 318.172 | 318.172–318.172 | n/a |
| submit_to_present mean | 14.380 | 14.380–14.380 | n/a |
| submit_to_present p99 | 38.651 | 38.651–38.651 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 300.459 | 321.855 | 331.687 | 341.478 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 8.00 | 8.00–8.00 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | 0.0969 |

Render device counters: unsupported by this backend.
