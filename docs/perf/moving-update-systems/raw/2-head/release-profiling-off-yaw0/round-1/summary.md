| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 14.060 | 14.060–14.060 | n/a |
| frame p95 | 16.220 | 16.220–16.220 | n/a |
| frame p99 | 16.630 | 16.630–16.630 | n/a |
| steady frame avg | 14.110 | 14.110–14.110 | n/a |
| steady frame p95 | 16.210 | 16.210–16.210 | n/a |
| steady frame p99 | 16.630 | 16.630–16.630 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.031 | 0.031–0.031 | n/a |
| frame split RENDER | 5.149 | 5.149–5.149 | n/a |
| frame split GPU | 11.248 | 11.248–11.248 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -2.364 | -2.364–-2.364 | n/a |
| GPU frame commandBufferSpans | 11.248 | 11.248–11.248 | n/a |
| GPU frame envelope | 11.248 | 11.248–11.248 | n/a |
| input_to_present mean | 19.138 | 19.138–19.138 | n/a |
| input_to_present p99 | 33.916 | 33.916–33.916 | n/a |
| cursor_to_present mean | 16.946 | 16.946–16.946 | n/a |
| cursor_to_present p99 | 19.626 | 19.626–19.626 | n/a |
| frame_start_to_submit mean | 5.263 | 5.263–5.263 | n/a |
| frame_start_to_submit p99 | 7.617 | 7.617–7.617 | n/a |
| submit_to_present mean | 11.752 | 11.752–11.752 | n/a |
| submit_to_present p99 | 12.267 | 12.267–12.267 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 14.115 | 16.207 | 16.634 | 16.904 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.80 | 0.80–0.80 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 11.56% (0-3) | 0=14 1=5 2=5 3=2 9=199 | 0.0005 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 5.009 | 5.009–5.009 | 7 | 1502.0 |
| bufferStagedBytes | 25096.747 | 25096.747–25096.747 | 2112944 | 6829968.0 |
| bufferStagedGpuCopies | 5.009 | 5.009–5.009 | 7 | 1502.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 13.000 | 13.000–13.000 | 13 | 3900.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 319.6 | 319.6–319.6 |
