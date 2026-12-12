| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 11.460 | 11.460–11.460 | n/a |
| frame p95 | 11.580 | 11.580–11.580 | n/a |
| frame p99 | 12.460 | 12.460–12.460 | n/a |
| steady frame avg | 11.470 | 11.470–11.470 | n/a |
| steady frame p95 | 11.580 | 11.580–11.580 | n/a |
| steady frame p99 | 11.670 | 11.670–11.670 | n/a |
| frame split INPUT | 0.001 | 0.001–0.001 | n/a |
| frame split UPDATE | 0.013 | 0.013–0.013 | n/a |
| frame split RENDER | 0.421 | 0.421–0.421 | n/a |
| frame split GPU | 10.996 | 10.996–10.996 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 0.027 | 0.027–0.027 | n/a |
| GPU frame commandBufferSpans | 10.996 | 10.996–10.996 | n/a |
| GPU frame envelope | 10.996 | 10.996–10.996 | n/a |
| input_to_present mean | 15.075 | 15.075–15.075 | n/a |
| input_to_present p99 | 23.060 | 23.060–23.060 | n/a |
| cursor_to_present mean | 11.488 | 11.488–11.488 | n/a |
| cursor_to_present p99 | 11.689 | 11.689–11.689 | n/a |
| frame_start_to_submit mean | 0.498 | 0.498–0.498 | n/a |
| frame_start_to_submit p99 | 0.672 | 0.672–0.672 | n/a |
| submit_to_present mean | 11.070 | 11.070–11.070 | n/a |
| submit_to_present p99 | 11.228 | 11.228–11.228 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 11.473 | 11.583 | 11.673 | 11.859 |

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
| bufferStagedPatches | 5.236 | 5.236–5.236 | 8 | 1647.0 |
| bufferStagedBytes | 239821.209 | 239821.209–239821.209 | 2128572 | 124787100.0 |
| bufferFullReplacements | 13.129 | 13.129–13.129 | 19 | 4067.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 361.7 | 361.7–361.7 |
