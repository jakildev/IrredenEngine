| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 8.400 | 8.400–8.400 | n/a |
| frame p95 | 8.970 | 8.970–8.970 | n/a |
| frame p99 | 9.150 | 9.150–9.150 | n/a |
| steady frame avg | 8.330 | 8.330–8.330 | n/a |
| steady frame p95 | 8.930 | 8.930–8.930 | n/a |
| steady frame p99 | 9.090 | 9.090–9.090 | n/a |
| frame split INPUT | 0.017 | 0.017–0.017 | n/a |
| frame split UPDATE | 0.355 | 0.355–0.355 | n/a |
| frame split RENDER | 1.494 | 1.494–1.494 | n/a |
| frame split GPU | 4.890 | 4.890–4.890 | n/a |
| frame split Pacing | 6.089 | 6.089–6.089 | n/a |
| frame split Remainder | -4.443 | -4.443–-4.443 | n/a |
| GPU frame commandBufferSpans | 4.890 | 4.890–4.890 | n/a |
| GPU frame envelope | 4.890 | 4.890–4.890 | n/a |
| input_to_present mean | 11.462 | 11.462–11.462 | n/a |
| input_to_present p99 | 16.973 | 16.973–16.973 | n/a |
| cursor_to_present mean | 6.984 | 6.984–6.984 | n/a |
| cursor_to_present p99 | 8.884 | 8.884–8.884 | n/a |
| frame_start_to_submit mean | 2.194 | 2.194–2.194 | n/a |
| frame_start_to_submit p99 | 3.654 | 3.654–3.654 | n/a |
| submit_to_present mean | 5.291 | 5.291–5.291 | n/a |
| submit_to_present p99 | 6.750 | 6.750–6.750 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 8.334 | 8.933 | 9.095 | 9.155 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.50 | 0.50–0.50 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.0007 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 1 | 2.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 4194304 | 8388608.0 |
| bufferStagedPatches | 10.818 | 10.818–10.818 | 17 | 3200.0 |
| bufferStagedBytes | 567401.191 | 567401.191–567401.191 | 2333068 | 142598128.0 |
| bufferFullReplacements | 14.702 | 14.702–14.702 | 21 | 4368.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 187.0 | 187.0–187.0 |
