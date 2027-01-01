| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 9.980 | 9.980–9.980 | n/a |
| frame p95 | 11.400 | 11.400–11.400 | n/a |
| frame p99 | 12.260 | 12.260–12.260 | n/a |
| steady frame avg | 10.150 | 10.150–10.150 | n/a |
| steady frame p95 | 11.410 | 11.410–11.410 | n/a |
| steady frame p99 | 12.260 | 12.260–12.260 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.012 | 0.012–0.012 | n/a |
| frame split RENDER | 2.301 | 2.301–2.301 | n/a |
| frame split GPU | 8.759 | 8.759–8.759 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -1.093 | -1.093–-1.093 | n/a |
| GPU frame commandBufferSpans | 8.759 | 8.759–8.759 | n/a |
| GPU frame envelope | 8.759 | 8.759–8.759 | n/a |
| input_to_present mean | 15.345 | 15.345–15.345 | n/a |
| input_to_present p99 | 25.334 | 25.334–25.334 | n/a |
| cursor_to_present mean | 11.395 | 11.395–11.395 | n/a |
| cursor_to_present p99 | 15.895 | 15.895–15.895 | n/a |
| frame_start_to_submit mean | 2.372 | 2.372–2.372 | n/a |
| frame_start_to_submit p99 | 4.709 | 4.709–4.709 | n/a |
| submit_to_present mean | 9.051 | 9.051–9.051 | n/a |
| submit_to_present p99 | 11.441 | 11.441–11.441 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 10.153 | 11.412 | 12.258 | 13.105 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.60 | 0.60–0.60 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (358.800) | 103760 / 0 (296) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 9=49 11=1 12=166 13=9 | 0.0001 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 43.209 | 43.209–43.209 | 46 | 12950.0 |
| bufferStagedBytes | 560041.653 | 560041.653–560041.653 | 2129116 | 160928168.0 |
| bufferStagedGpuCopies | 43.209 | 43.209–43.209 | 46 | 12950.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 29.062 | 29.062–29.062 | 35 | 8681.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 4.973 | 4.973–4.973 | 5 | 1492.0 |
| draws | 10.907 | 10.907–10.907 | 11 | 3272.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 746.6 | 746.6–746.6 |
