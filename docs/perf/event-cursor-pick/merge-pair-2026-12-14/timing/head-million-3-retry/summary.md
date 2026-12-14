| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 11.530 | 11.530–11.530 | n/a |
| frame p95 | 11.800 | 11.800–11.800 | n/a |
| frame p99 | 11.930 | 11.930–11.930 | n/a |
| steady frame avg | 11.530 | 11.530–11.530 | n/a |
| steady frame p95 | 11.770 | 11.770–11.770 | n/a |
| steady frame p99 | 11.860 | 11.860–11.860 | n/a |
| frame split INPUT | 0.001 | 0.001–0.001 | n/a |
| frame split UPDATE | 0.013 | 0.013–0.013 | n/a |
| frame split RENDER | 0.445 | 0.445–0.445 | n/a |
| frame split GPU | 11.054 | 11.054–11.054 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 0.016 | 0.016–0.016 | n/a |
| GPU frame commandBufferSpans | 11.054 | 11.054–11.054 | n/a |
| GPU frame envelope | 11.054 | 11.054–11.054 | n/a |
| input_to_present mean | 15.109 | 15.109–15.109 | n/a |
| input_to_present p99 | 23.503 | 23.503–23.503 | n/a |
| cursor_to_present mean | 11.552 | 11.552–11.552 | n/a |
| cursor_to_present p99 | 12.104 | 12.104–12.104 | n/a |
| frame_start_to_submit mean | 0.505 | 0.505–0.505 | n/a |
| frame_start_to_submit p99 | 0.869 | 0.869–0.869 | n/a |
| submit_to_present mean | 11.124 | 11.124–11.124 | n/a |
| submit_to_present p99 | 11.451 | 11.451–11.451 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 11.527 | 11.774 | 11.864 | 11.954 |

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
| bufferStagedPatches | 5.804 | 5.804–5.804 | 8 | 1801.0 |
| bufferStagedBytes | 634348.711 | 634348.711–634348.711 | 2128572 | 234621236.0 |
| bufferFullReplacements | 14.084 | 14.084–14.084 | 19 | 4308.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 334.1 | 334.1–334.1 |
