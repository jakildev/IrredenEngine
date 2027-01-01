| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 20.100 | 20.100–20.100 | n/a |
| frame p95 | 20.740 | 20.740–20.740 | n/a |
| frame p99 | 21.090 | 21.090–21.090 | n/a |
| steady frame avg | 20.080 | 20.080–20.080 | n/a |
| steady frame p95 | 20.680 | 20.680–20.680 | n/a |
| steady frame p99 | 20.870 | 20.870–20.870 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.068 | 0.068–0.068 | n/a |
| frame split RENDER | 1.193 | 1.193–1.193 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 18.841 | 18.841–18.841 | n/a |
| input_to_present mean | 19.930 | 19.930–19.930 | n/a |
| input_to_present p99 | 20.653 | 20.653–20.653 | n/a |
| cursor_to_present mean | 14.543 | 14.543–14.543 | n/a |
| cursor_to_present p99 | 15.268 | 15.268–15.268 | n/a |
| frame_start_to_submit mean | 6.623 | 6.623–6.623 | n/a |
| frame_start_to_submit p99 | 7.157 | 7.157–7.157 | n/a |
| submit_to_present mean | 13.334 | 13.334–13.334 | n/a |
| submit_to_present p99 | 14.321 | 14.321–14.321 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 20.083 | 20.684 | 20.874 | 21.153 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.20 | 1.20–1.20 | 2 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | not measured | not measured | 0.1244 |

Render device counters: unsupported by this backend.
