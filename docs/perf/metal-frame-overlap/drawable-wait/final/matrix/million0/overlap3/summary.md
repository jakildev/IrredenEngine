| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 11.400 | 11.400–11.400 | n/a |
| frame p95 | 11.630 | 11.630–11.630 | n/a |
| frame p99 | 11.890 | 11.890–11.890 | n/a |
| steady frame avg | 11.410 | 11.410–11.410 | n/a |
| steady frame p95 | 11.650 | 11.650–11.650 | n/a |
| steady frame p99 | 11.890 | 11.890–11.890 | n/a |
| frame split INPUT | 0.001 | 0.001–0.001 | n/a |
| frame split UPDATE | 0.012 | 0.012–0.012 | n/a |
| frame split RENDER | 0.399 | 0.399–0.399 | n/a |
| frame split GPU | 10.940 | 10.940–10.940 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 0.051 | 0.051–0.051 | n/a |
| GPU frame commandBufferSpans | 10.940 | 10.940–10.940 | n/a |
| GPU frame envelope | 10.940 | 10.940–10.940 | n/a |
| input_to_present mean | 15.043 | 15.043–15.043 | n/a |
| input_to_present p99 | 23.202 | 23.202–23.202 | n/a |
| cursor_to_present mean | 11.425 | 11.425–11.425 | n/a |
| cursor_to_present p99 | 11.786 | 11.786–11.786 | n/a |
| frame_start_to_submit mean | 0.494 | 0.494–0.494 | n/a |
| frame_start_to_submit p99 | 0.976 | 0.976–0.976 | n/a |
| submit_to_present mean | 11.010 | 11.010–11.010 | n/a |
| submit_to_present p99 | 11.148 | 11.148–11.148 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 11.413 | 11.654 | 11.887 | 11.982 |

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
| bufferStagedPatches | 5.364 | 5.364–5.364 | 8 | 1622.0 |
| bufferStagedBytes | 361199.289 | 361199.289–361199.289 | 2128572 | 118198664.0 |
| bufferFullReplacements | 13.178 | 13.178–13.178 | 19 | 3974.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 333.8 | 333.8–333.8 |
