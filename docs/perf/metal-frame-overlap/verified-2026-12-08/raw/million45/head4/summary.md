| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 9.770 | 9.770–9.770 | n/a |
| frame p95 | 10.130 | 10.130–10.130 | n/a |
| frame p99 | 10.710 | 10.710–10.710 | n/a |
| steady frame avg | 9.740 | 9.740–9.740 | n/a |
| steady frame p95 | 10.010 | 10.010–10.010 | n/a |
| steady frame p99 | 10.510 | 10.510–10.510 | n/a |
| frame split INPUT | 0.001 | 0.001–0.001 | n/a |
| frame split UPDATE | 0.015 | 0.015–0.015 | n/a |
| frame split RENDER | 1.265 | 1.265–1.265 | n/a |
| frame split GPU | 9.046 | 9.046–9.046 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -0.562 | -0.562–-0.562 | n/a |
| GPU frame commandBufferSpans | 9.046 | 9.046–9.046 | n/a |
| GPU frame envelope | 9.046 | 9.046–9.046 | n/a |
| input_to_present mean | 14.468 | 14.468–14.468 | n/a |
| input_to_present p99 | 20.953 | 20.953–20.953 | n/a |
| cursor_to_present mean | 10.401 | 10.401–10.401 | n/a |
| cursor_to_present p99 | 11.557 | 11.557–11.557 | n/a |
| frame_start_to_submit mean | 1.316 | 1.316–1.316 | n/a |
| frame_start_to_submit p99 | 2.092 | 2.092–2.092 | n/a |
| submit_to_present mean | 9.118 | 9.118–9.118 | n/a |
| submit_to_present p99 | 10.231 | 10.231–10.231 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 9.735 | 10.006 | 10.510 | 11.038 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.60 | 0.60–0.60 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 58.310 (0.000) | 58515 / 0 (300) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | 0.0003 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 45.489 | 45.489–45.489 | 46 | 13639.0 |
| bufferStagedBytes | 1909946.240 | 1909946.240–1909946.240 | 2129116 | 565977684.0 |
| bufferFullReplacements | 32.089 | 32.089–32.089 | 35 | 9622.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 5.000 | 5.000–5.000 | 5 | 1500.0 |
| draws | 11.000 | 11.000–11.000 | 11 | 3300.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 755.7 | 755.7–755.7 |
