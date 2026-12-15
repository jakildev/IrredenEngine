| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 9.870 | 9.870–9.870 | n/a |
| frame p95 | 10.570 | 10.570–10.570 | n/a |
| frame p99 | 11.020 | 11.020–11.020 | n/a |
| steady frame avg | 9.910 | 9.910–9.910 | n/a |
| steady frame p95 | 10.660 | 10.660–10.660 | n/a |
| steady frame p99 | 11.020 | 11.020–11.020 | n/a |
| frame split INPUT | 0.001 | 0.001–0.001 | n/a |
| frame split UPDATE | 0.012 | 0.012–0.012 | n/a |
| frame split RENDER | 0.703 | 0.703–0.703 | n/a |
| frame split GPU | 8.919 | 8.919–8.919 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 0.239 | 0.239–0.239 | n/a |
| GPU frame commandBufferSpans | 8.919 | 8.919–8.919 | n/a |
| GPU frame envelope | 8.919 | 8.919–8.919 | n/a |
| input_to_present mean | 13.747 | 13.747–13.747 | n/a |
| input_to_present p99 | 20.708 | 20.708–20.708 | n/a |
| cursor_to_present mean | 9.734 | 9.734–9.734 | n/a |
| cursor_to_present p99 | 10.885 | 10.885–10.885 | n/a |
| frame_start_to_submit mean | 0.772 | 0.772–0.772 | n/a |
| frame_start_to_submit p99 | 1.210 | 1.210–1.210 | n/a |
| submit_to_present mean | 8.994 | 8.994–8.994 | n/a |
| submit_to_present p99 | 10.273 | 10.273–10.273 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 9.905 | 10.655 | 11.021 | 11.358 |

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
