| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 10.130 | 10.130–10.130 | n/a |
| frame p95 | 10.890 | 10.890–10.890 | n/a |
| frame p99 | 11.170 | 11.170–11.170 | n/a |
| steady frame avg | 10.150 | 10.150–10.150 | n/a |
| steady frame p95 | 10.860 | 10.860–10.860 | n/a |
| steady frame p99 | 11.170 | 11.170–11.170 | n/a |
| frame split INPUT | 0.001 | 0.001–0.001 | n/a |
| frame split UPDATE | 0.010 | 0.010–0.010 | n/a |
| frame split RENDER | 0.935 | 0.935–0.935 | n/a |
| frame split GPU | 8.938 | 8.938–8.938 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 0.246 | 0.246–0.246 | n/a |
| GPU frame commandBufferSpans | 8.938 | 8.938–8.938 | n/a |
| GPU frame envelope | 8.938 | 8.938–8.938 | n/a |
| input_to_present mean | 13.957 | 13.957–13.957 | n/a |
| input_to_present p99 | 21.428 | 21.428–21.428 | n/a |
| cursor_to_present mean | 9.967 | 9.967–9.967 | n/a |
| cursor_to_present p99 | 11.043 | 11.043–11.043 | n/a |
| frame_start_to_submit mean | 0.969 | 0.969–0.969 | n/a |
| frame_start_to_submit p99 | 1.509 | 1.509–1.509 | n/a |
| submit_to_present mean | 9.019 | 9.019–9.019 | n/a |
| submit_to_present p99 | 10.103 | 10.103–10.103 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 10.147 | 10.862 | 11.173 | 11.343 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.60 | 0.60–0.60 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 58.310 (0.000) | 58515 / 0 (300) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 224 / 225 | 0 | 0.0003 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 43.000 | 43.000–43.000 | 43 | 12900.0 |
| bufferStagedBytes | 16320.000 | 16320.000–16320.000 | 16320 | 4896000.0 |
| bufferFullReplacements | 28.000 | 28.000–28.000 | 28 | 8400.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 5.000 | 5.000–5.000 | 5 | 1500.0 |
| draws | 11.000 | 11.000–11.000 | 11 | 3300.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 755.4 | 755.4–755.4 |
