| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 11.780 | 11.780–11.780 | n/a |
| frame p95 | 12.000 | 12.000–12.000 | n/a |
| frame p99 | 12.140 | 12.140–12.140 | n/a |
| steady frame avg | 11.770 | 11.770–11.770 | n/a |
| steady frame p95 | 12.000 | 12.000–12.000 | n/a |
| steady frame p99 | 12.090 | 12.090–12.090 | n/a |
| frame split INPUT | 0.001 | 0.001–0.001 | n/a |
| frame split UPDATE | 0.013 | 0.013–0.013 | n/a |
| frame split RENDER | 0.354 | 0.354–0.354 | n/a |
| frame split GPU | 11.173 | 11.173–11.173 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 0.238 | 0.238–0.238 | n/a |
| GPU frame commandBufferSpans | 11.173 | 11.173–11.173 | n/a |
| GPU frame envelope | 11.173 | 11.173–11.173 | n/a |
| input_to_present mean | 15.087 | 15.087–15.087 | n/a |
| input_to_present p99 | 23.701 | 23.701–23.701 | n/a |
| cursor_to_present mean | 11.608 | 11.608–11.608 | n/a |
| cursor_to_present p99 | 11.895 | 11.895–11.895 | n/a |
| frame_start_to_submit mean | 0.405 | 0.405–0.405 | n/a |
| frame_start_to_submit p99 | 0.538 | 0.538–0.538 | n/a |
| submit_to_present mean | 11.236 | 11.236–11.236 | n/a |
| submit_to_present p99 | 11.530 | 11.530–11.530 | n/a |
| presented_drawable_wait mean | 0.009 | 0.009–0.009 | n/a |
| presented_drawable_wait p99 | 0.017 | 0.017–0.017 | n/a |
| frame_cpu_work mean | 0.395 | 0.395–0.395 | n/a |
| frame_cpu_work p99 | 0.520 | 0.520–0.520 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 11.774 | 12.001 | 12.092 | 12.636 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.70 | 0.70–0.70 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 224 / 225 | 0 | 0.0004 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 5.000 | 5.000–5.000 | 5 | 1500.0 |
| bufferStagedBytes | 15776.000 | 15776.000–15776.000 | 15776 | 4732800.0 |
| bufferFullReplacements | 13.000 | 13.000–13.000 | 13 | 3900.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 347.6 | 347.6–347.6 |
