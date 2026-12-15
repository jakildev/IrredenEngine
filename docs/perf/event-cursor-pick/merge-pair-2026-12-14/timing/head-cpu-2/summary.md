| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 14.070 | 14.070–14.070 | n/a |
| frame p95 | 19.410 | 19.410–19.410 | n/a |
| frame p99 | 27.180 | 27.180–27.180 | n/a |
| steady frame avg | 14.000 | 14.000–14.000 | n/a |
| steady frame p95 | 19.170 | 19.170–19.170 | n/a |
| steady frame p99 | 25.710 | 25.710–25.710 | n/a |
| frame split INPUT | 0.002 | 0.002–0.002 | n/a |
| frame split UPDATE | 5.911 | 5.911–5.911 | n/a |
| frame split RENDER | 3.540 | 3.540–3.540 | n/a |
| frame split GPU | 3.435 | 3.435–3.435 | n/a |
| frame split Pacing | 0.348 | 0.348–0.348 | n/a |
| frame split Remainder | 0.834 | 0.834–0.834 | n/a |
| GPU frame commandBufferSpans | 3.435 | 3.435–3.435 | n/a |
| GPU frame envelope | 3.435 | 3.435–3.435 | n/a |
| input_to_present mean | 15.896 | 15.896–15.896 | n/a |
| input_to_present p99 | 23.150 | 23.150–23.150 | n/a |
| cursor_to_present mean | 7.642 | 7.642–7.642 | n/a |
| cursor_to_present p99 | 12.394 | 12.394–12.394 | n/a |
| frame_start_to_submit mean | 9.422 | 9.422–9.422 | n/a |
| frame_start_to_submit p99 | 17.814 | 17.814–17.814 | n/a |
| submit_to_present mean | 4.121 | 4.121–4.121 | n/a |
| submit_to_present p99 | 8.670 | 8.670–8.670 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 14.001 | 19.175 | 25.707 | 26.146 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.80 | 0.80–0.80 | 5 |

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
| sampled at each frame end | 188.2 | 188.2–188.2 |
