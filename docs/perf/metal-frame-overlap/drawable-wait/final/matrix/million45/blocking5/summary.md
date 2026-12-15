| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 9.740 | 9.740–9.740 | n/a |
| frame p95 | 10.480 | 10.480–10.480 | n/a |
| frame p99 | 10.920 | 10.920–10.920 | n/a |
| steady frame avg | 9.730 | 9.730–9.730 | n/a |
| steady frame p95 | 10.470 | 10.470–10.470 | n/a |
| steady frame p99 | 10.910 | 10.910–10.910 | n/a |
| frame split INPUT | 0.001 | 0.001–0.001 | n/a |
| frame split UPDATE | 0.010 | 0.010–0.010 | n/a |
| frame split RENDER | 0.604 | 0.604–0.604 | n/a |
| frame split GPU | 8.894 | 8.894–8.894 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 0.231 | 0.231–0.231 | n/a |
| GPU frame commandBufferSpans | 8.894 | 8.894–8.894 | n/a |
| GPU frame envelope | 8.894 | 8.894–8.894 | n/a |
| input_to_present mean | 13.603 | 13.603–13.603 | n/a |
| input_to_present p99 | 20.328 | 20.328–20.328 | n/a |
| cursor_to_present mean | 9.553 | 9.553–9.553 | n/a |
| cursor_to_present p99 | 10.719 | 10.719–10.719 | n/a |
| frame_start_to_submit mean | 0.613 | 0.613–0.613 | n/a |
| frame_start_to_submit p99 | 0.735 | 0.735–0.735 | n/a |
| submit_to_present mean | 8.958 | 8.958–8.958 | n/a |
| submit_to_present p99 | 10.109 | 10.109–10.109 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 9.729 | 10.469 | 10.915 | 11.131 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.60 | 0.60–0.60 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 58.310 (0.000) | 58515 / 0 (300) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 224 / 225 | 0 | 0.0004 |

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
