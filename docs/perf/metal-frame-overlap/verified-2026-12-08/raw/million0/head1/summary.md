| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 11.500 | 11.500–11.500 | n/a |
| frame p95 | 11.600 | 11.600–11.600 | n/a |
| frame p99 | 11.880 | 11.880–11.880 | n/a |
| steady frame avg | 11.500 | 11.500–11.500 | n/a |
| steady frame p95 | 11.590 | 11.590–11.590 | n/a |
| steady frame p99 | 11.830 | 11.830–11.830 | n/a |
| frame split INPUT | 0.001 | 0.001–0.001 | n/a |
| frame split UPDATE | 0.011 | 0.011–0.011 | n/a |
| frame split RENDER | 0.393 | 0.393–0.393 | n/a |
| frame split GPU | 11.047 | 11.047–11.047 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 0.043 | 0.043–0.043 | n/a |
| GPU frame commandBufferSpans | 11.047 | 11.047–11.047 | n/a |
| GPU frame envelope | 11.047 | 11.047–11.047 | n/a |
| input_to_present mean | 15.065 | 15.065–15.065 | n/a |
| input_to_present p99 | 23.279 | 23.279–23.279 | n/a |
| cursor_to_present mean | 11.519 | 11.519–11.519 | n/a |
| cursor_to_present p99 | 11.860 | 11.860–11.860 | n/a |
| frame_start_to_submit mean | 0.473 | 0.473–0.473 | n/a |
| frame_start_to_submit p99 | 0.810 | 0.810–0.810 | n/a |
| submit_to_present mean | 11.123 | 11.123–11.123 | n/a |
| submit_to_present p99 | 11.445 | 11.445–11.445 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 11.499 | 11.586 | 11.828 | 12.157 |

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
| bufferStagedPatches | 5.973 | 5.973–5.973 | 8 | 1796.0 |
| bufferStagedBytes | 728806.418 | 728806.418–728806.418 | 2128572 | 224213536.0 |
| bufferFullReplacements | 14.271 | 14.271–14.271 | 19 | 4284.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 334.1 | 334.1–334.1 |
