| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 12.970 | 12.970–12.970 | n/a |
| frame p95 | 15.580 | 15.580–15.580 | n/a |
| frame p99 | 31.530 | 31.530–31.530 | n/a |
| steady frame avg | 12.530 | 12.530–12.530 | n/a |
| steady frame p95 | 15.100 | 15.100–15.100 | n/a |
| steady frame p99 | 19.220 | 19.220–19.220 | n/a |
| frame split INPUT | 0.001 | 0.001–0.001 | n/a |
| frame split UPDATE | 5.279 | 5.279–5.279 | n/a |
| frame split RENDER | 3.494 | 3.494–3.494 | n/a |
| frame split GPU | 2.838 | 2.838–2.838 | n/a |
| frame split Pacing | 0.491 | 0.491–0.491 | n/a |
| frame split Remainder | 0.863 | 0.863–0.863 | n/a |
| GPU frame commandBufferSpans | 2.838 | 2.838–2.838 | n/a |
| GPU frame envelope | 2.838 | 2.838–2.838 | n/a |
| input_to_present mean | 15.218 | 15.218–15.218 | n/a |
| input_to_present p99 | 21.374 | 21.374–21.374 | n/a |
| cursor_to_present mean | 6.799 | 6.799–6.799 | n/a |
| cursor_to_present p99 | 12.100 | 12.100–12.100 | n/a |
| frame_start_to_submit mean | 8.567 | 8.567–8.567 | n/a |
| frame_start_to_submit p99 | 11.007 | 11.007–11.007 | n/a |
| submit_to_present mean | 3.335 | 3.335–3.335 | n/a |
| submit_to_present p99 | 8.357 | 8.357–8.357 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 12.531 | 15.098 | 19.220 | 19.376 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.80 | 0.80–0.80 | 5 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | 0.0004 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 1 | 1.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 4194304 | 4194304.0 |
| bufferStagedPatches | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| bufferStagedBytes | 148.000 | 148.000–148.000 | 148 | 44400.0 |
| bufferFullReplacements | 15.000 | 15.000–15.000 | 18 | 4503.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 188.2 | 188.2–188.2 |
