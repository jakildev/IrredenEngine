| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 9.760 | 9.760–9.760 | n/a |
| frame p95 | 10.090 | 10.090–10.090 | n/a |
| frame p99 | 10.590 | 10.590–10.590 | n/a |
| steady frame avg | 9.740 | 9.740–9.740 | n/a |
| steady frame p95 | 10.090 | 10.090–10.090 | n/a |
| steady frame p99 | 10.540 | 10.540–10.540 | n/a |
| frame split INPUT | 0.001 | 0.001–0.001 | n/a |
| frame split UPDATE | 0.015 | 0.015–0.015 | n/a |
| frame split RENDER | 1.262 | 1.262–1.262 | n/a |
| frame split GPU | 9.048 | 9.048–9.048 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -0.565 | -0.565–-0.565 | n/a |
| GPU frame commandBufferSpans | 9.048 | 9.048–9.048 | n/a |
| GPU frame envelope | 9.048 | 9.048–9.048 | n/a |
| input_to_present mean | 14.483 | 14.483–14.483 | n/a |
| input_to_present p99 | 21.307 | 21.307–21.307 | n/a |
| cursor_to_present mean | 10.423 | 10.423–10.423 | n/a |
| cursor_to_present p99 | 11.595 | 11.595–11.595 | n/a |
| frame_start_to_submit mean | 1.341 | 1.341–1.341 | n/a |
| frame_start_to_submit p99 | 2.098 | 2.098–2.098 | n/a |
| submit_to_present mean | 9.114 | 9.114–9.114 | n/a |
| submit_to_present p99 | 10.241 | 10.241–10.241 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 9.743 | 10.085 | 10.540 | 10.669 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.60 | 0.60–0.60 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 58.310 (0.000) | 58515 / 0 (300) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | 0.0001 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 45.569 | 45.569–45.569 | 46 | 13661.0 |
| bufferStagedBytes | 1920378.311 | 1920378.311–1920378.311 | 2129116 | 574585148.0 |
| bufferFullReplacements | 32.222 | 32.222–32.222 | 35 | 9655.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 5.000 | 5.000–5.000 | 5 | 1500.0 |
| draws | 11.000 | 11.000–11.000 | 11 | 3300.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 755.7 | 755.7–755.7 |
