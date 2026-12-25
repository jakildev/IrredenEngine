| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 9.700 | 9.700–9.700 | n/a |
| frame p95 | 11.390 | 11.390–11.390 | n/a |
| frame p99 | 12.780 | 12.780–12.780 | n/a |
| steady frame avg | 9.860 | 9.860–9.860 | n/a |
| steady frame p95 | 11.430 | 11.430–11.430 | n/a |
| steady frame p99 | 12.780 | 12.780–12.780 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.017 | 0.017–0.017 | n/a |
| frame split RENDER | 0.906 | 0.906–0.906 | n/a |
| frame split GPU | 9.070 | 9.070–9.070 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -0.291 | -0.291–-0.291 | n/a |
| GPU frame commandBufferSpans | 9.070 | 9.070–9.070 | n/a |
| GPU frame envelope | 9.070 | 9.070–9.070 | n/a |
| input_to_present mean | 14.423 | 14.423–14.423 | n/a |
| input_to_present p99 | 25.374 | 25.374–25.374 | n/a |
| cursor_to_present mean | 10.439 | 10.439–10.439 | n/a |
| cursor_to_present p99 | 16.226 | 16.226–16.226 | n/a |
| frame_start_to_submit mean | 1.173 | 1.173–1.173 | n/a |
| frame_start_to_submit p99 | 4.226 | 4.226–4.226 | n/a |
| submit_to_present mean | 9.320 | 9.320–9.320 | n/a |
| submit_to_present p99 | 12.677 | 12.677–12.677 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 9.859 | 11.431 | 12.779 | 15.824 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.60 | 0.60–0.60 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (358.800) | 103760 / 0 (297) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 4=39 5=43 6=50 7=51 8=40 10=1 11=1 | 0.0001 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 44.409 | 44.409–44.409 | 46 | 13319.0 |
| bufferStagedBytes | 1414341.884 | 1414341.884–1414341.884 | 2129116 | 424933900.0 |
| bufferStagedGpuCopies | 44.409 | 44.409–44.409 | 46 | 13319.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 31.436 | 31.436–31.436 | 35 | 9394.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 4.973 | 4.973–4.973 | 5 | 1492.0 |
| draws | 10.907 | 10.907–10.907 | 11 | 3272.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 746.6 | 746.6–746.6 |
