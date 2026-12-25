| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 8.980 | 8.980–8.980 | n/a |
| frame p95 | 9.660 | 9.660–9.660 | n/a |
| frame p99 | 10.070 | 10.070–10.070 | n/a |
| steady frame avg | 8.970 | 8.970–8.970 | n/a |
| steady frame p95 | 9.550 | 9.550–9.550 | n/a |
| steady frame p99 | 10.000 | 10.000–10.000 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.016 | 0.016–0.016 | n/a |
| frame split RENDER | 0.833 | 0.833–0.833 | n/a |
| frame split GPU | 7.873 | 7.873–7.873 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 0.257 | 0.257–0.257 | n/a |
| GPU frame commandBufferSpans | 7.873 | 7.873–7.873 | n/a |
| GPU frame envelope | 7.873 | 7.873–7.873 | n/a |
| input_to_present mean | 12.969 | 12.969–12.969 | n/a |
| input_to_present p99 | 18.745 | 18.745–18.745 | n/a |
| cursor_to_present mean | 8.795 | 8.795–8.795 | n/a |
| cursor_to_present p99 | 9.808 | 9.808–9.808 | n/a |
| frame_start_to_submit mean | 0.893 | 0.893–0.893 | n/a |
| frame_start_to_submit p99 | 1.075 | 1.075–1.075 | n/a |
| submit_to_present mean | 7.949 | 7.949–7.949 | n/a |
| submit_to_present p99 | 8.943 | 8.943–8.943 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 8.966 | 9.548 | 10.003 | 10.212 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.50 | 0.50–0.50 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 45.000 (0.000) | 51719 / 0 (300) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | 0.00% (0-3) | 4=49 5=34 6=58 7=52 8=30 11=1 13=1 | 0.0003 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 43.000 | 43.000–43.000 | 43 | 12900.0 |
| bufferStagedBytes | 16320.000 | 16320.000–16320.000 | 16320 | 4896000.0 |
| bufferStagedGpuCopies | 43.000 | 43.000–43.000 | 43 | 12900.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 28.000 | 28.000–28.000 | 28 | 8400.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 5.000 | 5.000–5.000 | 5 | 1500.0 |
| draws | 11.000 | 11.000–11.000 | 11 | 3300.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 741.2 | 741.2–741.2 |
