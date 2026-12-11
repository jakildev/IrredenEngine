| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 64.270 | 64.270–64.270 | n/a |
| frame p95 | 67.250 | 67.250–67.250 | n/a |
| frame p99 | 101.540 | 101.540–101.540 | n/a |
| steady frame avg | 62.860 | 62.860–62.860 | n/a |
| steady frame p95 | 66.900 | 66.900–66.900 | n/a |
| steady frame p99 | 67.350 | 67.350–67.350 | n/a |
| frame split INPUT | 0.007 | 0.007–0.007 | n/a |
| frame split UPDATE | 44.640 | 44.640–44.640 | n/a |
| frame split RENDER | 6.858 | 6.858–6.858 | n/a |
| frame split GPU | 11.169 | 11.169–11.169 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 1.598 | 1.598–1.598 | n/a |
| GPU frame commandBufferSpans | 11.169 | 11.169–11.169 | n/a |
| GPU frame envelope | 11.169 | 11.169–11.169 | n/a |
| input_to_present mean | 30.162 | 30.162–30.162 | n/a |
| input_to_present p99 | 31.288 | 31.288–31.288 | n/a |
| cursor_to_present mean | 18.465 | 18.465–18.465 | n/a |
| cursor_to_present p99 | 18.904 | 18.904–18.904 | n/a |
| frame_start_to_submit mean | 51.076 | 51.076–51.076 | n/a |
| frame_start_to_submit p99 | 55.543 | 55.543–55.543 | n/a |
| submit_to_present mean | 11.639 | 11.639–11.639 | n/a |
| submit_to_present p99 | 12.095 | 12.095–12.095 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 62.863 | 66.902 | 67.345 | 71.234 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 3.80 | 3.80–3.80 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | 0.0008 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 3 | 5.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 41943040 | 62914560.0 |
| bufferStagedPatches | 6.000 | 6.000–6.000 | 9 | 1803.0 |
| bufferStagedBytes | 15998101.262 | 15998101.262–15998101.262 | 36140776 | 4819795672.0 |
| bufferFullReplacements | 13.000 | 13.000–13.000 | 13 | 3900.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 334.1 | 334.1–334.1 |
