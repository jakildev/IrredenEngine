| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 14.500 | 14.500–14.500 | n/a |
| frame p95 | 16.230 | 16.230–16.230 | n/a |
| frame p99 | 30.970 | 30.970–30.970 | n/a |
| steady frame avg | 13.920 | 13.920–13.920 | n/a |
| steady frame p95 | 15.710 | 15.710–15.710 | n/a |
| steady frame p99 | 18.770 | 18.770–18.770 | n/a |
| frame split INPUT | 0.002 | 0.002–0.002 | n/a |
| frame split UPDATE | 7.018 | 7.018–7.018 | n/a |
| frame split RENDER | 3.491 | 3.491–3.491 | n/a |
| frame split GPU | 2.791 | 2.791–2.791 | n/a |
| frame split Pacing | 0.281 | 0.281–0.281 | n/a |
| frame split Remainder | 0.921 | 0.921–0.921 | n/a |
| GPU frame commandBufferSpans | 2.791 | 2.791–2.791 | n/a |
| GPU frame envelope | 2.791 | 2.791–2.791 | n/a |
| input_to_present mean | 15.864 | 15.864–15.864 | n/a |
| input_to_present p99 | 22.175 | 22.175–22.175 | n/a |
| cursor_to_present mean | 6.716 | 6.716–6.716 | n/a |
| cursor_to_present p99 | 10.483 | 10.483–10.483 | n/a |
| frame_start_to_submit mean | 10.199 | 10.199–10.199 | n/a |
| frame_start_to_submit p99 | 11.931 | 11.931–11.931 | n/a |
| submit_to_present mean | 3.265 | 3.265–3.265 | n/a |
| submit_to_present p99 | 7.012 | 7.012–7.012 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 13.917 | 15.714 | 18.772 | 20.251 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.90 | 0.90–0.90 | 6 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | 0.001 |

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
