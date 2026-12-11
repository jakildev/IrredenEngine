| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 12.160 | 12.160–12.160 | n/a |
| frame p95 | 14.810 | 14.810–14.810 | n/a |
| frame p99 | 28.160 | 28.160–28.160 | n/a |
| steady frame avg | 11.550 | 11.550–11.550 | n/a |
| steady frame p95 | 14.560 | 14.560–14.560 | n/a |
| steady frame p99 | 15.560 | 15.560–15.560 | n/a |
| frame split INPUT | 0.001 | 0.001–0.001 | n/a |
| frame split UPDATE | 5.203 | 5.203–5.203 | n/a |
| frame split RENDER | 3.526 | 3.526–3.526 | n/a |
| frame split GPU | 2.570 | 2.570–2.570 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 0.859 | 0.859–0.859 | n/a |
| GPU frame commandBufferSpans | 2.570 | 2.570–2.570 | n/a |
| GPU frame envelope | 2.570 | 2.570–2.570 | n/a |
| input_to_present mean | 15.621 | 15.621–15.621 | n/a |
| input_to_present p99 | 21.539 | 21.539–21.539 | n/a |
| cursor_to_present mean | 6.501 | 6.501–6.501 | n/a |
| cursor_to_present p99 | 8.359 | 8.359–8.359 | n/a |
| frame_start_to_submit mean | 8.413 | 8.413–8.413 | n/a |
| frame_start_to_submit p99 | 10.977 | 10.977–10.977 | n/a |
| submit_to_present mean | 3.000 | 3.000–3.000 | n/a |
| submit_to_present p99 | 4.871 | 4.871–4.871 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 11.546 | 14.556 | 15.556 | 18.568 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.70 | 0.70–0.70 | 6 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | 0.0004 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 1 | 1.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 4194304 | 4194304.0 |
| bufferStagedPatches | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| bufferStagedBytes | 148.000 | 148.000–148.000 | 148 | 44400.0 |
| bufferFullReplacements | 15.000 | 15.000–15.000 | 18 | 4503.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 213.9 | 213.9–213.9 |
