| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 14.350 | 14.350–14.350 | n/a |
| frame p95 | 15.750 | 15.750–15.750 | n/a |
| frame p99 | 44.160 | 44.160–44.160 | n/a |
| steady frame avg | 13.580 | 13.580–13.580 | n/a |
| steady frame p95 | 15.460 | 15.460–15.460 | n/a |
| steady frame p99 | 16.810 | 16.810–16.810 | n/a |
| frame split INPUT | 0.002 | 0.002–0.002 | n/a |
| frame split UPDATE | 6.834 | 6.834–6.834 | n/a |
| frame split RENDER | 3.500 | 3.500–3.500 | n/a |
| frame split GPU | 2.765 | 2.765–2.765 | n/a |
| frame split Pacing | 0.282 | 0.282–0.282 | n/a |
| frame split Remainder | 0.966 | 0.966–0.966 | n/a |
| GPU frame commandBufferSpans | 2.765 | 2.765–2.765 | n/a |
| GPU frame envelope | 2.765 | 2.765–2.765 | n/a |
| input_to_present mean | 15.838 | 15.838–15.838 | n/a |
| input_to_present p99 | 22.617 | 22.617–22.617 | n/a |
| cursor_to_present mean | 6.675 | 6.675–6.675 | n/a |
| cursor_to_present p99 | 8.753 | 8.753–8.753 | n/a |
| frame_start_to_submit mean | 9.908 | 9.908–9.908 | n/a |
| frame_start_to_submit p99 | 11.896 | 11.896–11.896 | n/a |
| submit_to_present mean | 3.217 | 3.217–3.217 | n/a |
| submit_to_present p99 | 5.253 | 5.253–5.253 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 13.580 | 15.463 | 16.815 | 17.108 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.90 | 0.90–0.90 | 6 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | 0.0003 |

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
| sampled at each frame end | 186.4 | 186.4–186.4 |
