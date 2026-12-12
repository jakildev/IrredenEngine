| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 11.780 | 11.780–11.780 | n/a |
| frame p95 | 12.300 | 12.300–12.300 | n/a |
| frame p99 | 12.510 | 12.510–12.510 | n/a |
| steady frame avg | 11.790 | 11.790–11.790 | n/a |
| steady frame p95 | 12.280 | 12.280–12.280 | n/a |
| steady frame p99 | 12.440 | 12.440–12.440 | n/a |
| frame split INPUT | 0.004 | 0.004–0.004 | n/a |
| frame split UPDATE | 0.037 | 0.037–0.037 | n/a |
| frame split RENDER | 1.235 | 1.235–1.235 | n/a |
| frame split GPU | 11.015 | 11.015–11.015 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -0.509 | -0.509–-0.509 | n/a |
| GPU frame commandBufferSpans | 11.015 | 11.015–11.015 | n/a |
| GPU frame envelope | 11.015 | 11.015–11.015 | n/a |
| input_to_present mean | 15.912 | 15.912–15.912 | n/a |
| input_to_present p99 | 25.042 | 25.042–25.042 | n/a |
| cursor_to_present mean | 12.440 | 12.440–12.440 | n/a |
| cursor_to_present p99 | 13.123 | 13.123–13.123 | n/a |
| frame_start_to_submit mean | 1.453 | 1.453–1.453 | n/a |
| frame_start_to_submit p99 | 2.231 | 2.231–2.231 | n/a |
| submit_to_present mean | 11.104 | 11.104–11.104 | n/a |
| submit_to_present p99 | 11.274 | 11.274–11.274 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 11.791 | 12.284 | 12.435 | 12.819 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.70 | 0.70–0.70 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | 0.0002 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 7.018 | 7.018–7.018 | 8 | 2115.0 |
| bufferStagedBytes | 1764312.249 | 1764312.249–1764312.249 | 2128572 | 526690196.0 |
| bufferFullReplacements | 15.022 | 15.022–15.022 | 19 | 4536.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 361.7 | 361.7–361.7 |
