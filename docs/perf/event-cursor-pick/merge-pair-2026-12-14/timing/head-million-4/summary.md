| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 11.540 | 11.540–11.540 | n/a |
| frame p95 | 11.860 | 11.860–11.860 | n/a |
| frame p99 | 12.330 | 12.330–12.330 | n/a |
| steady frame avg | 11.570 | 11.570–11.570 | n/a |
| steady frame p95 | 11.950 | 11.950–11.950 | n/a |
| steady frame p99 | 12.330 | 12.330–12.330 | n/a |
| frame split INPUT | 0.001 | 0.001–0.001 | n/a |
| frame split UPDATE | 0.013 | 0.013–0.013 | n/a |
| frame split RENDER | 0.432 | 0.432–0.432 | n/a |
| frame split GPU | 11.065 | 11.065–11.065 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 0.032 | 0.032–0.032 | n/a |
| GPU frame commandBufferSpans | 11.065 | 11.065–11.065 | n/a |
| GPU frame envelope | 11.065 | 11.065–11.065 | n/a |
| input_to_present mean | 15.193 | 15.193–15.193 | n/a |
| input_to_present p99 | 23.701 | 23.701–23.701 | n/a |
| cursor_to_present mean | 11.615 | 11.615–11.615 | n/a |
| cursor_to_present p99 | 12.416 | 12.416–12.416 | n/a |
| frame_start_to_submit mean | 0.563 | 0.563–0.563 | n/a |
| frame_start_to_submit p99 | 1.396 | 1.396–1.396 | n/a |
| submit_to_present mean | 11.142 | 11.142–11.142 | n/a |
| submit_to_present p99 | 11.499 | 11.499–11.499 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 11.570 | 11.953 | 12.325 | 12.576 |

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
| bufferStagedPatches | 5.951 | 5.951–5.951 | 8 | 1790.0 |
| bufferStagedBytes | 746822.791 | 746822.791–746822.791 | 2128572 | 224119768.0 |
| bufferFullReplacements | 14.240 | 14.240–14.240 | 19 | 4288.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 334.1 | 334.1–334.1 |
