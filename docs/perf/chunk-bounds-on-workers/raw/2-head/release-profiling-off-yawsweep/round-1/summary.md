| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 10.270 | 10.270–10.270 | n/a |
| frame p95 | 11.740 | 11.740–11.740 | n/a |
| frame p99 | 12.360 | 12.360–12.360 | n/a |
| steady frame avg | 10.500 | 10.500–10.500 | n/a |
| steady frame p95 | 11.900 | 11.900–11.900 | n/a |
| steady frame p99 | 12.360 | 12.360–12.360 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.011 | 0.011–0.011 | n/a |
| frame split RENDER | 2.806 | 2.806–2.806 | n/a |
| frame split GPU | 8.800 | 8.800–8.800 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -1.348 | -1.348–-1.348 | n/a |
| GPU frame commandBufferSpans | 8.800 | 8.800–8.800 | n/a |
| GPU frame envelope | 8.800 | 8.800–8.800 | n/a |
| input_to_present mean | 15.959 | 15.959–15.959 | n/a |
| input_to_present p99 | 25.928 | 25.928–25.928 | n/a |
| cursor_to_present mean | 12.049 | 12.049–12.049 | n/a |
| cursor_to_present p99 | 15.414 | 15.414–15.414 | n/a |
| frame_start_to_submit mean | 2.899 | 2.899–2.899 | n/a |
| frame_start_to_submit p99 | 5.212 | 5.212–5.212 | n/a |
| submit_to_present mean | 9.175 | 9.175–9.175 | n/a |
| submit_to_present p99 | 12.007 | 12.007–12.007 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 10.500 | 11.901 | 12.362 | 13.325 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.60 | 0.60–0.60 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (358.800) | 103760 / 0 (296) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 9=76 10=74 13=75 | 0.0002 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 43.027 | 43.027–43.027 | 46 | 12899.0 |
| bufferStagedBytes | 437830.080 | 437830.080–437830.080 | 2129116 | 125010636.0 |
| bufferStagedGpuCopies | 43.027 | 43.027–43.027 | 46 | 12899.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 28.591 | 28.591–28.591 | 35 | 8556.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 4.973 | 4.973–4.973 | 5 | 1492.0 |
| draws | 10.907 | 10.907–10.907 | 11 | 3272.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 746.6 | 746.6–746.6 |
