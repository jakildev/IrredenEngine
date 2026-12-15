| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 11.490 | 11.490–11.490 | n/a |
| frame p95 | 12.700 | 12.700–12.700 | n/a |
| frame p99 | 13.050 | 13.050–13.050 | n/a |
| steady frame avg | 11.370 | 11.370–11.370 | n/a |
| steady frame p95 | 11.560 | 11.560–11.560 | n/a |
| steady frame p99 | 11.820 | 11.820–11.820 | n/a |
| frame split INPUT | 0.002 | 0.002–0.002 | n/a |
| frame split UPDATE | 0.020 | 0.020–0.020 | n/a |
| frame split RENDER | 0.676 | 0.676–0.676 | n/a |
| frame split GPU | 10.961 | 10.961–10.961 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -0.165 | -0.165–-0.165 | n/a |
| GPU frame commandBufferSpans | 10.961 | 10.961–10.961 | n/a |
| GPU frame envelope | 10.961 | 10.961–10.961 | n/a |
| input_to_present mean | 15.063 | 15.063–15.063 | n/a |
| input_to_present p99 | 23.030 | 23.030–23.030 | n/a |
| cursor_to_present mean | 11.454 | 11.454–11.454 | n/a |
| cursor_to_present p99 | 11.851 | 11.851–11.851 | n/a |
| frame_start_to_submit mean | 0.500 | 0.500–0.500 | n/a |
| frame_start_to_submit p99 | 0.896 | 0.896–0.896 | n/a |
| submit_to_present mean | 11.024 | 11.024–11.024 | n/a |
| submit_to_present p99 | 11.176 | 11.176–11.176 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 11.371 | 11.562 | 11.817 | 11.912 |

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
| bufferStagedPatches | 5.978 | 5.978–5.978 | 8 | 1894.0 |
| bufferStagedBytes | 783966.862 | 783966.862–783966.862 | 2128572 | 306315648.0 |
| bufferFullReplacements | 14.111 | 14.111–14.111 | 19 | 4408.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 333.8 | 333.8–333.8 |
