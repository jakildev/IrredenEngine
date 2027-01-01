| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 16.200 | 16.200–16.200 | n/a |
| frame p95 | 16.750 | 16.750–16.750 | n/a |
| frame p99 | 17.780 | 17.780–17.780 | n/a |
| steady frame avg | 16.180 | 16.180–16.180 | n/a |
| steady frame p95 | 16.730 | 16.730–16.730 | n/a |
| steady frame p99 | 17.290 | 17.290–17.290 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.043 | 0.043–0.043 | n/a |
| frame split RENDER | 1.246 | 1.246–1.246 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder (includes GPU time) | 14.908 | 14.908–14.908 | n/a |
| input_to_present mean | 16.832 | 16.832–16.832 | n/a |
| input_to_present p99 | 32.153 | 32.153–32.153 | n/a |
| cursor_to_present mean | 16.271 | 16.271–16.271 | n/a |
| cursor_to_present p99 | 18.601 | 18.601–18.601 | n/a |
| frame_start_to_submit mean | 1.717 | 1.717–1.717 | n/a |
| frame_start_to_submit p99 | 2.661 | 2.661–2.661 | n/a |
| submit_to_present mean | 15.009 | 15.009–15.009 | n/a |
| submit_to_present p99 | 17.174 | 17.174–17.174 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 16.184 | 16.728 | 17.289 | 17.882 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.00 | 1.00–1.00 | 2 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | False | 0 / 0 | 0 | 0 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | not measured | not measured | 0.0839 |

Render device counters: unsupported by this backend.
