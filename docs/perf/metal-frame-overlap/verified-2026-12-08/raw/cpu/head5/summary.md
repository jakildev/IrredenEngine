| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 14.650 | 14.650–14.650 | n/a |
| frame p95 | 19.420 | 19.420–19.420 | n/a |
| frame p99 | 35.290 | 35.290–35.290 | n/a |
| steady frame avg | 13.940 | 13.940–13.940 | n/a |
| steady frame p95 | 16.210 | 16.210–16.210 | n/a |
| steady frame p99 | 20.070 | 20.070–20.070 | n/a |
| frame split INPUT | 0.001 | 0.001–0.001 | n/a |
| frame split UPDATE | 7.108 | 7.108–7.108 | n/a |
| frame split RENDER | 3.527 | 3.527–3.527 | n/a |
| frame split GPU | 2.945 | 2.945–2.945 | n/a |
| frame split Pacing | 0.268 | 0.268–0.268 | n/a |
| frame split Remainder | 0.796 | 0.796–0.796 | n/a |
| GPU frame commandBufferSpans | 2.945 | 2.945–2.945 | n/a |
| GPU frame envelope | 2.945 | 2.945–2.945 | n/a |
| input_to_present mean | 15.979 | 15.979–15.979 | n/a |
| input_to_present p99 | 22.624 | 22.624–22.624 | n/a |
| cursor_to_present mean | 6.778 | 6.778–6.778 | n/a |
| cursor_to_present p99 | 11.806 | 11.806–11.806 | n/a |
| frame_start_to_submit mean | 10.259 | 10.259–10.259 | n/a |
| frame_start_to_submit p99 | 12.192 | 12.192–12.192 | n/a |
| submit_to_present mean | 3.295 | 3.295–3.295 | n/a |
| submit_to_present p99 | 8.320 | 8.320–8.320 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 13.939 | 16.213 | 20.070 | 21.059 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.90 | 0.90–0.90 | 5 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | 0.0002 |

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
