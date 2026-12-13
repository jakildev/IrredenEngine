| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 241.680 | 241.680–241.680 | n/a |
| frame p95 | 249.650 | 249.650–249.650 | n/a |
| frame p99 | 254.060 | 254.060–254.060 | n/a |
| steady frame avg | 241.560 | 241.560–241.560 | n/a |
| steady frame p95 | 250.070 | 250.070–250.070 | n/a |
| steady frame p99 | 253.770 | 253.770–253.770 | n/a |
| frame split INPUT | 0.013 | 0.013–0.013 | n/a |
| frame split UPDATE | 210.701 | 210.701–210.701 | n/a |
| frame split RENDER | 11.938 | 11.938–11.938 | n/a |
| frame split GPU | 17.366 | 17.366–17.366 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 1.667 | 1.667–1.667 | n/a |
| GPU frame commandBufferSpans | 17.366 | 17.366–17.366 | n/a |
| GPU frame envelope | 17.366 | 17.366–17.366 | n/a |
| input_to_present mean | 56.241 | 56.241–56.241 | n/a |
| input_to_present p99 | 65.770 | 65.770–65.770 | n/a |
| cursor_to_present mean | 29.842 | 29.842–29.842 | n/a |
| cursor_to_present p99 | 39.240 | 39.240–39.240 | n/a |
| frame_start_to_submit mean | 223.461 | 223.461–223.461 | n/a |
| frame_start_to_submit p99 | 231.638 | 231.638–231.638 | n/a |
| submit_to_present mean | 17.930 | 17.930–17.930 | n/a |
| submit_to_present p99 | 27.204 | 27.204–27.204 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 241.561 | 250.067 | 253.773 | 255.670 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 8.00 | 8.00–8.00 | 8 |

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
| bufferStagedBytes | 15998103.751 | 15998103.751–15998103.751 | 36140776 | 4819788168.0 |
| bufferFullReplacements | 13.000 | 13.000–13.000 | 13 | 3900.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 334.1 | 334.1–334.1 |
