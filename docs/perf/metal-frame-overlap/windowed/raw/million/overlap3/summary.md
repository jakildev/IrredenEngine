| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 11.800 | 11.800–11.800 | n/a |
| frame p95 | 12.400 | 12.400–12.400 | n/a |
| frame p99 | 13.130 | 13.130–13.130 | n/a |
| steady frame avg | 11.780 | 11.780–11.780 | n/a |
| steady frame p95 | 12.400 | 12.400–12.400 | n/a |
| steady frame p99 | 13.130 | 13.130–13.130 | n/a |
| frame split INPUT | 0.005 | 0.005–0.005 | n/a |
| frame split UPDATE | 0.039 | 0.039–0.039 | n/a |
| frame split RENDER | 1.334 | 1.334–1.334 | n/a |
| frame split GPU | 11.016 | 11.016–11.016 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -0.595 | -0.595–-0.595 | n/a |
| GPU frame commandBufferSpans | 11.016 | 11.016–11.016 | n/a |
| GPU frame envelope | 11.016 | 11.016–11.016 | n/a |
| input_to_present mean | 15.993 | 15.993–15.993 | n/a |
| input_to_present p99 | 25.172 | 25.172–25.172 | n/a |
| cursor_to_present mean | 12.479 | 12.479–12.479 | n/a |
| cursor_to_present p99 | 13.499 | 13.499–13.499 | n/a |
| frame_start_to_submit mean | 1.471 | 1.471–1.471 | n/a |
| frame_start_to_submit p99 | 2.786 | 2.786–2.786 | n/a |
| submit_to_present mean | 11.121 | 11.121–11.121 | n/a |
| submit_to_present p99 | 11.756 | 11.756–11.756 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 11.783 | 12.395 | 13.126 | 13.721 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.70 | 0.70–0.70 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | 0.0003 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 7.204 | 7.204–7.204 | 8 | 2161.0 |
| bufferStagedBytes | 1785593.138 | 1785593.138–1785593.138 | 2128572 | 535672732.0 |
| bufferFullReplacements | 15.502 | 15.502–15.502 | 19 | 4642.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 361.7 | 361.7–361.7 |
