| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 11.690 | 11.690–11.690 | n/a |
| frame p95 | 11.990 | 11.990–11.990 | n/a |
| frame p99 | 12.320 | 12.320–12.320 | n/a |
| steady frame avg | 11.700 | 11.700–11.700 | n/a |
| steady frame p95 | 11.970 | 11.970–11.970 | n/a |
| steady frame p99 | 12.320 | 12.320–12.320 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.018 | 0.018–0.018 | n/a |
| frame split RENDER | 0.462 | 0.462–0.462 | n/a |
| frame split GPU | 10.965 | 10.965–10.965 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 0.242 | 0.242–0.242 | n/a |
| GPU frame commandBufferSpans | 10.965 | 10.965–10.965 | n/a |
| GPU frame envelope | 10.965 | 10.965–10.965 | n/a |
| input_to_present mean | 15.038 | 15.038–15.038 | n/a |
| input_to_present p99 | 23.693 | 23.693–23.693 | n/a |
| cursor_to_present mean | 11.530 | 11.530–11.530 | n/a |
| cursor_to_present p99 | 12.158 | 12.158–12.158 | n/a |
| frame_start_to_submit mean | 0.535 | 0.535–0.535 | n/a |
| frame_start_to_submit p99 | 0.670 | 0.670–0.670 | n/a |
| submit_to_present mean | 11.049 | 11.049–11.049 | n/a |
| submit_to_present p99 | 11.636 | 11.636–11.636 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 11.704 | 11.974 | 12.320 | 12.365 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.70 | 0.70–0.70 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | 0.00% (0-3) | 4=37 5=35 6=56 7=42 8=55 | 0.0004 |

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
