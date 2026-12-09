| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 11.720 | 11.720–11.720 | n/a |
| frame p95 | 12.030 | 12.030–12.030 | n/a |
| frame p99 | 12.120 | 12.120–12.120 | n/a |
| steady frame avg | 11.710 | 11.710–11.710 | n/a |
| steady frame p95 | 11.990 | 11.990–11.990 | n/a |
| steady frame p99 | 12.060 | 12.060–12.060 | n/a |
| frame split INPUT | 0.001 | 0.001–0.001 | n/a |
| frame split UPDATE | 0.012 | 0.012–0.012 | n/a |
| frame split RENDER | 0.382 | 0.382–0.382 | n/a |
| frame split GPU | 11.091 | 11.091–11.091 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 0.232 | 0.232–0.232 | n/a |
| GPU frame commandBufferSpans | 11.091 | 11.091–11.091 | n/a |
| GPU frame envelope | 11.091 | 11.091–11.091 | n/a |
| input_to_present mean | 15.062 | 15.062–15.062 | n/a |
| input_to_present p99 | 23.491 | 23.491–23.491 | n/a |
| cursor_to_present mean | 11.534 | 11.534–11.534 | n/a |
| cursor_to_present p99 | 11.882 | 11.882–11.882 | n/a |
| frame_start_to_submit mean | 0.401 | 0.401–0.401 | n/a |
| frame_start_to_submit p99 | 0.521 | 0.521–0.521 | n/a |
| submit_to_present mean | 11.161 | 11.161–11.161 | n/a |
| submit_to_present p99 | 11.503 | 11.503–11.503 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 11.707 | 11.990 | 12.058 | 12.240 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.70 | 0.70–0.70 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 224 / 225 | 0 | 0.0004 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 5.000 | 5.000–5.000 | 5 | 1500.0 |
| bufferStagedBytes | 15776.000 | 15776.000–15776.000 | 15776 | 4732800.0 |
| bufferFullReplacements | 13.000 | 13.000–13.000 | 13 | 3900.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 334.1 | 334.1–334.1 |
