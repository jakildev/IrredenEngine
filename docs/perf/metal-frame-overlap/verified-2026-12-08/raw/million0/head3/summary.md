| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 11.500 | 11.500–11.500 | n/a |
| frame p95 | 11.580 | 11.580–11.580 | n/a |
| frame p99 | 11.690 | 11.690–11.690 | n/a |
| steady frame avg | 11.500 | 11.500–11.500 | n/a |
| steady frame p95 | 11.570 | 11.570–11.570 | n/a |
| steady frame p99 | 11.650 | 11.650–11.650 | n/a |
| frame split INPUT | 0.001 | 0.001–0.001 | n/a |
| frame split UPDATE | 0.011 | 0.011–0.011 | n/a |
| frame split RENDER | 0.377 | 0.377–0.377 | n/a |
| frame split GPU | 11.073 | 11.073–11.073 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 0.040 | 0.040–0.040 | n/a |
| GPU frame commandBufferSpans | 11.073 | 11.073–11.073 | n/a |
| GPU frame envelope | 11.073 | 11.073–11.073 | n/a |
| input_to_present mean | 15.120 | 15.120–15.120 | n/a |
| input_to_present p99 | 23.237 | 23.237–23.237 | n/a |
| cursor_to_present mean | 11.523 | 11.523–11.523 | n/a |
| cursor_to_present p99 | 11.844 | 11.844–11.844 | n/a |
| frame_start_to_submit mean | 0.458 | 0.458–0.458 | n/a |
| frame_start_to_submit p99 | 0.601 | 0.601–0.601 | n/a |
| submit_to_present mean | 11.137 | 11.137–11.137 | n/a |
| submit_to_present p99 | 11.455 | 11.455–11.455 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 11.502 | 11.571 | 11.646 | 11.948 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.70 | 0.70–0.70 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | 0.0001 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 6.022 | 6.022–6.022 | 8 | 1812.0 |
| bufferStagedBytes | 775479.609 | 775479.609–775479.609 | 2128572 | 236859056.0 |
| bufferFullReplacements | 14.462 | 14.462–14.462 | 19 | 4348.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 334.1 | 334.1–334.1 |
