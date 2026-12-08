| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 9.800 | 9.800–9.800 | n/a |
| frame p95 | 10.120 | 10.120–10.120 | n/a |
| frame p99 | 10.900 | 10.900–10.900 | n/a |
| steady frame avg | 9.810 | 9.810–9.810 | n/a |
| steady frame p95 | 10.120 | 10.120–10.120 | n/a |
| steady frame p99 | 10.890 | 10.890–10.890 | n/a |
| frame split INPUT | 0.001 | 0.001–0.001 | n/a |
| frame split UPDATE | 0.015 | 0.015–0.015 | n/a |
| frame split RENDER | 1.272 | 1.272–1.272 | n/a |
| frame split GPU | 9.072 | 9.072–9.072 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -0.555 | -0.555–-0.555 | n/a |
| GPU frame commandBufferSpans | 9.072 | 9.072–9.072 | n/a |
| GPU frame envelope | 9.072 | 9.072–9.072 | n/a |
| input_to_present mean | 14.535 | 14.535–14.535 | n/a |
| input_to_present p99 | 21.678 | 21.678–21.678 | n/a |
| cursor_to_present mean | 10.490 | 10.490–10.490 | n/a |
| cursor_to_present p99 | 11.943 | 11.943–11.943 | n/a |
| frame_start_to_submit mean | 1.359 | 1.359–1.359 | n/a |
| frame_start_to_submit p99 | 2.457 | 2.457–2.457 | n/a |
| submit_to_present mean | 9.166 | 9.166–9.166 | n/a |
| submit_to_present p99 | 10.738 | 10.738–10.738 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 9.806 | 10.124 | 10.888 | 10.955 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.60 | 0.60–0.60 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 58.310 (0.000) | 58515 / 0 (300) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | 0.0002 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 45.467 | 45.467–45.467 | 46 | 13643.0 |
| bufferStagedBytes | 1863689.796 | 1863689.796–1863689.796 | 2129116 | 563974284.0 |
| bufferFullReplacements | 32.124 | 32.124–32.124 | 35 | 9627.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 5.000 | 5.000–5.000 | 5 | 1500.0 |
| draws | 11.000 | 11.000–11.000 | 11 | 3300.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 755.7 | 755.7–755.7 |
