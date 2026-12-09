| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 9.760 | 9.760–9.760 | n/a |
| frame p95 | 10.240 | 10.240–10.240 | n/a |
| frame p99 | 10.840 | 10.840–10.840 | n/a |
| steady frame avg | 9.750 | 9.750–9.750 | n/a |
| steady frame p95 | 10.290 | 10.290–10.290 | n/a |
| steady frame p99 | 10.840 | 10.840–10.840 | n/a |
| frame split INPUT | 0.001 | 0.001–0.001 | n/a |
| frame split UPDATE | 0.014 | 0.014–0.014 | n/a |
| frame split RENDER | 1.121 | 1.121–1.121 | n/a |
| frame split GPU | 9.082 | 9.082–9.082 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -0.459 | -0.459–-0.459 | n/a |
| GPU frame commandBufferSpans | 9.082 | 9.082–9.082 | n/a |
| GPU frame envelope | 9.082 | 9.082–9.082 | n/a |
| input_to_present mean | 14.390 | 14.390–14.390 | n/a |
| input_to_present p99 | 21.961 | 21.961–21.961 | n/a |
| cursor_to_present mean | 10.329 | 10.329–10.329 | n/a |
| cursor_to_present p99 | 12.547 | 12.547–12.547 | n/a |
| frame_start_to_submit mean | 1.195 | 1.195–1.195 | n/a |
| frame_start_to_submit p99 | 2.515 | 2.515–2.515 | n/a |
| submit_to_present mean | 9.167 | 9.167–9.167 | n/a |
| submit_to_present p99 | 10.708 | 10.708–10.708 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 9.750 | 10.286 | 10.836 | 11.368 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.60 | 0.60–0.60 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 58.310 (0.000) | 58515 / 0 (301) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | 0.0003 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 45.187 | 45.187–45.187 | 46 | 13582.0 |
| bufferStagedBytes | 1684859.164 | 1684859.164–1684859.164 | 2129116 | 521702736.0 |
| bufferFullReplacements | 31.773 | 31.773–31.773 | 35 | 9567.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 5.000 | 5.000–5.000 | 5 | 1500.0 |
| draws | 11.000 | 11.000–11.000 | 11 | 3300.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 755.7 | 755.7–755.7 |
