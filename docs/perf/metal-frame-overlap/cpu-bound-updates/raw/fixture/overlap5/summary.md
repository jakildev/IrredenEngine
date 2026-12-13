| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 16.840 | 16.840–16.840 | n/a |
| frame p95 | 16.870 | 16.870–16.870 | n/a |
| frame p99 | 22.340 | 22.340–22.340 | n/a |
| steady frame avg | 16.530 | 16.530–16.530 | n/a |
| steady frame p95 | 16.870 | 16.870–16.870 | n/a |
| steady frame p99 | 16.960 | 16.960–16.960 | n/a |
| frame split INPUT | 0.002 | 0.002–0.002 | n/a |
| frame split UPDATE | 5.598 | 5.598–5.598 | n/a |
| frame split RENDER | 5.296 | 5.296–5.296 | n/a |
| frame split GPU | 11.184 | 11.184–11.184 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -5.243 | -5.243–-5.243 | n/a |
| GPU frame commandBufferSpans | 11.184 | 11.184–11.184 | n/a |
| GPU frame envelope | 11.184 | 11.184–11.184 | n/a |
| input_to_present mean | 22.635 | 22.635–22.635 | n/a |
| input_to_present p99 | 23.155 | 23.155–23.155 | n/a |
| cursor_to_present mean | 16.846 | 16.846–16.846 | n/a |
| cursor_to_present p99 | 17.352 | 17.352–17.352 | n/a |
| frame_start_to_submit mean | 10.902 | 10.902–10.902 | n/a |
| frame_start_to_submit p99 | 11.343 | 11.343–11.343 | n/a |
| submit_to_present mean | 11.621 | 11.621–11.621 | n/a |
| submit_to_present p99 | 12.079 | 12.079–12.079 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 16.534 | 16.867 | 16.961 | 17.037 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.00 | 1.00–1.00 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.0004 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 3 | 5.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 41943040 | 62914560.0 |
| bufferStagedPatches | 6.027 | 6.027–6.027 | 9 | 1947.0 |
| bufferStagedBytes | 16016243.307 | 16016243.307–16016243.307 | 36140776 | 4922151560.0 |
| bufferFullReplacements | 13.053 | 13.053–13.053 | 19 | 4178.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 363.7 | 363.7–363.7 |
