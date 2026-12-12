| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 16.910 | 16.910–16.910 | n/a |
| frame p95 | 16.930 | 16.930–16.930 | n/a |
| frame p99 | 23.160 | 23.160–23.160 | n/a |
| steady frame avg | 16.650 | 16.650–16.650 | n/a |
| steady frame p95 | 16.930 | 16.930–16.930 | n/a |
| steady frame p99 | 17.030 | 17.030–17.030 | n/a |
| frame split INPUT | 0.002 | 0.002–0.002 | n/a |
| frame split UPDATE | 5.813 | 5.813–5.813 | n/a |
| frame split RENDER | 5.269 | 5.269–5.269 | n/a |
| frame split GPU | 11.210 | 11.210–11.210 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -5.381 | -5.381–-5.381 | n/a |
| GPU frame commandBufferSpans | 11.210 | 11.210–11.210 | n/a |
| GPU frame envelope | 11.210 | 11.210–11.210 | n/a |
| input_to_present mean | 22.695 | 22.695–22.695 | n/a |
| input_to_present p99 | 23.270 | 23.270–23.270 | n/a |
| cursor_to_present mean | 16.830 | 16.830–16.830 | n/a |
| cursor_to_present p99 | 17.295 | 17.295–17.295 | n/a |
| frame_start_to_submit mean | 11.095 | 11.095–11.095 | n/a |
| frame_start_to_submit p99 | 11.613 | 11.613–11.613 | n/a |
| submit_to_present mean | 11.633 | 11.633–11.633 | n/a |
| submit_to_present p99 | 12.068 | 12.068–12.068 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 16.645 | 16.935 | 17.025 | 17.109 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.00 | 1.00–1.00 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.0002 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 3 | 5.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 41943040 | 62914560.0 |
| bufferStagedPatches | 6.000 | 6.000–6.000 | 9 | 1938.0 |
| bufferStagedBytes | 15997681.351 | 15997681.351–15997681.351 | 36140776 | 4915862324.0 |
| bufferFullReplacements | 13.000 | 13.000–13.000 | 19 | 4132.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 363.7 | 363.7–363.7 |
