| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 26.750 | 26.750–26.750 | n/a |
| frame p95 | 28.660 | 28.660–28.660 | n/a |
| frame p99 | 33.730 | 33.730–33.730 | n/a |
| steady frame avg | 25.650 | 25.650–25.650 | n/a |
| steady frame p95 | 28.530 | 28.530–28.530 | n/a |
| steady frame p99 | 28.900 | 28.900–28.900 | n/a |
| frame split INPUT | 0.003 | 0.003–0.003 | n/a |
| frame split UPDATE | 8.701 | 8.701–8.701 | n/a |
| frame split RENDER | 5.308 | 5.308–5.308 | n/a |
| frame split GPU | 11.249 | 11.249–11.249 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 1.492 | 1.492–1.492 | n/a |
| GPU frame commandBufferSpans | 11.249 | 11.249–11.249 | n/a |
| GPU frame envelope | 11.249 | 11.249–11.249 | n/a |
| input_to_present mean | 22.461 | 22.461–22.461 | n/a |
| input_to_present p99 | 23.074 | 23.074–23.074 | n/a |
| cursor_to_present mean | 16.925 | 16.925–16.925 | n/a |
| cursor_to_present p99 | 17.423 | 17.423–17.423 | n/a |
| frame_start_to_submit mean | 13.819 | 13.819–13.819 | n/a |
| frame_start_to_submit p99 | 16.855 | 16.855–16.855 | n/a |
| submit_to_present mean | 11.675 | 11.675–11.675 | n/a |
| submit_to_present p99 | 12.159 | 12.159–12.159 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 25.651 | 28.533 | 28.898 | 29.034 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.60 | 1.60–1.60 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | 0.0005 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 3 | 5.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 41943040 | 62914560.0 |
| bufferStagedPatches | 6.000 | 6.000–6.000 | 9 | 1803.0 |
| bufferStagedBytes | 15996043.236 | 15996043.236–15996043.236 | 36140776 | 4819791240.0 |
| bufferFullReplacements | 13.000 | 13.000–13.000 | 13 | 3900.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 334.1 | 334.1–334.1 |
