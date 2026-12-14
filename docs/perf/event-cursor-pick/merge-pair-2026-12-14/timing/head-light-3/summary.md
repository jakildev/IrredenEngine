| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 8.350 | 8.350–8.350 | n/a |
| frame p95 | 8.830 | 8.830–8.830 | n/a |
| frame p99 | 9.300 | 9.300–9.300 | n/a |
| steady frame avg | 8.330 | 8.330–8.330 | n/a |
| steady frame p95 | 8.810 | 8.810–8.810 | n/a |
| steady frame p99 | 9.250 | 9.250–9.250 | n/a |
| frame split INPUT | 0.013 | 0.013–0.013 | n/a |
| frame split UPDATE | 0.265 | 0.265–0.265 | n/a |
| frame split RENDER | 1.205 | 1.205–1.205 | n/a |
| frame split GPU | 4.664 | 4.664–4.664 | n/a |
| frame split Pacing | 6.670 | 6.670–6.670 | n/a |
| frame split Remainder | -4.464 | -4.464–-4.464 | n/a |
| GPU frame commandBufferSpans | 4.664 | 4.664–4.664 | n/a |
| GPU frame envelope | 4.664 | 4.664–4.664 | n/a |
| input_to_present mean | 10.696 | 10.696–10.696 | n/a |
| input_to_present p99 | 15.989 | 15.989–15.989 | n/a |
| cursor_to_present mean | 6.292 | 6.292–6.292 | n/a |
| cursor_to_present p99 | 7.821 | 7.821–7.821 | n/a |
| frame_start_to_submit mean | 1.483 | 1.483–1.483 | n/a |
| frame_start_to_submit p99 | 3.483 | 3.483–3.483 | n/a |
| submit_to_present mean | 5.132 | 5.132–5.132 | n/a |
| submit_to_present p99 | 6.715 | 6.715–6.715 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 8.333 | 8.810 | 9.246 | 9.299 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.50 | 0.50–0.50 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.0004 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 1 | 2.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 4194304 | 8388608.0 |
| bufferStagedPatches | 10.293 | 10.293–10.293 | 17 | 3109.0 |
| bufferStagedBytes | 324023.947 | 324023.947–324023.947 | 2333068 | 108608240.0 |
| bufferFullReplacements | 14.169 | 14.169–14.169 | 21 | 4271.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 187.0 | 187.0–187.0 |
