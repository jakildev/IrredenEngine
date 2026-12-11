| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 19.300 | 19.300–19.300 | n/a |
| frame p95 | 26.440 | 26.440–26.440 | n/a |
| frame p99 | 30.760 | 30.760–30.760 | n/a |
| steady frame avg | 16.470 | 16.470–16.470 | n/a |
| steady frame p95 | 21.560 | 21.560–21.560 | n/a |
| steady frame p99 | 26.290 | 26.290–26.290 | n/a |
| frame split INPUT | 0.003 | 0.003–0.003 | n/a |
| frame split UPDATE | 5.169 | 5.169–5.169 | n/a |
| frame split RENDER | 5.279 | 5.279–5.279 | n/a |
| frame split GPU | 11.227 | 11.227–11.227 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -2.378 | -2.378–-2.378 | n/a |
| GPU frame commandBufferSpans | 11.227 | 11.227–11.227 | n/a |
| GPU frame envelope | 11.227 | 11.227–11.227 | n/a |
| input_to_present mean | 21.902 | 21.902–21.902 | n/a |
| input_to_present p99 | 32.792 | 32.792–32.792 | n/a |
| cursor_to_present mean | 16.862 | 16.862–16.862 | n/a |
| cursor_to_present p99 | 17.440 | 17.440–17.440 | n/a |
| frame_start_to_submit mean | 9.800 | 9.800–9.800 | n/a |
| frame_start_to_submit p99 | 14.654 | 14.654–14.654 | n/a |
| submit_to_present mean | 11.643 | 11.643–11.643 | n/a |
| submit_to_present p99 | 12.229 | 12.229–12.229 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 16.470 | 21.555 | 26.286 | 27.246 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.10 | 1.10–1.10 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.0006 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 3 | 5.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 41943040 | 62914560.0 |
| bufferStagedPatches | 6.120 | 6.120–6.120 | 9 | 1830.0 |
| bufferStagedBytes | 16084177.476 | 16084177.476–16084177.476 | 36140776 | 4839748420.0 |
| bufferFullReplacements | 13.200 | 13.200–13.200 | 19 | 3945.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 334.1 | 334.1–334.1 |
