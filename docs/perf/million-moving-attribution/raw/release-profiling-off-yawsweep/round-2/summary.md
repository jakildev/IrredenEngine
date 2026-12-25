| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 9.480 | 9.480–9.480 | n/a |
| frame p95 | 10.950 | 10.950–10.950 | n/a |
| frame p99 | 12.110 | 12.110–12.110 | n/a |
| steady frame avg | 9.660 | 9.660–9.660 | n/a |
| steady frame p95 | 10.990 | 10.990–10.990 | n/a |
| steady frame p99 | 12.110 | 12.110–12.110 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.015 | 0.015–0.015 | n/a |
| frame split RENDER | 0.884 | 0.884–0.884 | n/a |
| frame split GPU | 8.883 | 8.883–8.883 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -0.305 | -0.305–-0.305 | n/a |
| GPU frame commandBufferSpans | 8.883 | 8.883–8.883 | n/a |
| GPU frame envelope | 8.883 | 8.883–8.883 | n/a |
| input_to_present mean | 14.243 | 14.243–14.243 | n/a |
| input_to_present p99 | 23.767 | 23.767–23.767 | n/a |
| cursor_to_present mean | 10.216 | 10.216–10.216 | n/a |
| cursor_to_present p99 | 14.396 | 14.396–14.396 | n/a |
| frame_start_to_submit mean | 1.131 | 1.131–1.131 | n/a |
| frame_start_to_submit p99 | 4.169 | 4.169–4.169 | n/a |
| submit_to_present mean | 9.136 | 9.136–9.136 | n/a |
| submit_to_present p99 | 11.480 | 11.480–11.480 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 9.662 | 10.988 | 12.112 | 13.113 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.60 | 0.60–0.60 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (358.800) | 103760 / 0 (295) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 4=45 5=32 6=64 7=25 8=59 | 0.0001 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 44.453 | 44.453–44.453 | 46 | 13363.0 |
| bufferStagedBytes | 1451763.787 | 1451763.787–1451763.787 | 2129116 | 454544300.0 |
| bufferStagedGpuCopies | 44.453 | 44.453–44.453 | 46 | 13363.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 31.480 | 31.480–31.480 | 35 | 9474.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 4.973 | 4.973–4.973 | 5 | 1492.0 |
| draws | 10.907 | 10.907–10.907 | 11 | 3272.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 746.6 | 746.6–746.6 |
