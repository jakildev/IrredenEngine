| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 22.720 | 22.720–22.720 | n/a |
| frame p95 | 27.040 | 27.040–27.040 | n/a |
| frame p99 | 29.060 | 29.060–29.060 | n/a |
| steady frame avg | 21.960 | 21.960–21.960 | n/a |
| steady frame p95 | 27.040 | 27.040–27.040 | n/a |
| steady frame p99 | 27.310 | 27.310–27.310 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 5.129 | 5.129–5.129 | n/a |
| frame split RENDER | 6.736 | 6.736–6.736 | n/a |
| frame split GPU | 15.095 | 15.095–15.095 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -4.235 | -4.235–-4.235 | n/a |
| GPU frame commandBufferSpans | 15.095 | 15.095–15.095 | n/a |
| GPU frame envelope | 15.095 | 15.095–15.095 | n/a |
| input_to_present mean | 27.421 | 27.421–27.421 | n/a |
| input_to_present p99 | 30.836 | 30.836–30.836 | n/a |
| cursor_to_present mean | 23.546 | 23.546–23.546 | n/a |
| cursor_to_present p99 | 26.856 | 26.856–26.856 | n/a |
| frame_start_to_submit mean | 12.032 | 12.032–12.032 | n/a |
| frame_start_to_submit p99 | 15.799 | 15.799–15.799 | n/a |
| submit_to_present mean | 16.647 | 16.647–16.647 | n/a |
| submit_to_present p99 | 19.501 | 19.501–19.501 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 21.959 | 27.044 | 27.310 | 27.379 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.30 | 1.30–1.30 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 4=56 5=43 6=40 7=39 8=47 | 0.0005 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 3 | 5.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 41943040 | 62914560.0 |
| bufferStagedPatches | 6.293 | 6.293–6.293 | 9 | 1871.0 |
| bufferStagedBytes | 16303299.982 | 16303299.982–16303299.982 | 36140776 | 4891213688.0 |
| bufferStagedGpuCopies | 9.591 | 9.591–9.591 | 14 | 2653.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 13.276 | 13.276–13.276 | 15 | 3962.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 335.6 | 335.6–335.6 |
