| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 11.930 | 11.930–11.930 | n/a |
| frame p95 | 12.360 | 12.360–12.360 | n/a |
| frame p99 | 12.810 | 12.810–12.810 | n/a |
| steady frame avg | 11.940 | 11.940–11.940 | n/a |
| steady frame p95 | 12.350 | 12.350–12.350 | n/a |
| steady frame p99 | 12.770 | 12.770–12.770 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.021 | 0.021–0.021 | n/a |
| frame split RENDER | 0.513 | 0.513–0.513 | n/a |
| frame split GPU | 11.128 | 11.128–11.128 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 0.266 | 0.266–0.266 | n/a |
| GPU frame commandBufferSpans | 11.128 | 11.128–11.128 | n/a |
| GPU frame envelope | 11.128 | 11.128–11.128 | n/a |
| input_to_present mean | 15.157 | 15.157–15.157 | n/a |
| input_to_present p99 | 24.357 | 24.357–24.357 | n/a |
| cursor_to_present mean | 11.751 | 11.751–11.751 | n/a |
| cursor_to_present p99 | 12.661 | 12.661–12.661 | n/a |
| frame_start_to_submit mean | 0.600 | 0.600–0.600 | n/a |
| frame_start_to_submit p99 | 0.716 | 0.716–0.716 | n/a |
| submit_to_present mean | 11.216 | 11.216–11.216 | n/a |
| submit_to_present p99 | 12.114 | 12.114–12.114 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 11.937 | 12.352 | 12.771 | 13.178 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.70 | 0.70–0.70 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | 0.00% (0-3) | 4=44 5=45 6=49 7=48 8=37 11=2 | 0.0004 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 5.000 | 5.000–5.000 | 5 | 1500.0 |
| bufferStagedBytes | 15776.000 | 15776.000–15776.000 | 15776 | 4732800.0 |
| bufferStagedGpuCopies | 5.000 | 5.000–5.000 | 5 | 1500.0 |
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
