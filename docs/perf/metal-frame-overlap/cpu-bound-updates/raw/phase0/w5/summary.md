| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 29.470 | 29.470–29.470 | n/a |
| frame p95 | 30.920 | 30.920–30.920 | n/a |
| frame p99 | 45.180 | 45.180–45.180 | n/a |
| steady frame avg | 28.220 | 28.220–28.220 | n/a |
| steady frame p95 | 30.690 | 30.690–30.690 | n/a |
| steady frame p99 | 31.000 | 31.000–31.000 | n/a |
| frame split INPUT | 0.003 | 0.003–0.003 | n/a |
| frame split UPDATE | 11.215 | 11.215–11.215 | n/a |
| frame split RENDER | 5.515 | 5.515–5.515 | n/a |
| frame split GPU | 11.259 | 11.259–11.259 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 1.476 | 1.476–1.476 | n/a |
| GPU frame commandBufferSpans | 11.259 | 11.259–11.259 | n/a |
| GPU frame envelope | 11.259 | 11.259–11.259 | n/a |
| input_to_present mean | 23.553 | 23.553–23.553 | n/a |
| input_to_present p99 | 24.221 | 24.221–24.221 | n/a |
| cursor_to_present mean | 17.127 | 17.127–17.127 | n/a |
| cursor_to_present p99 | 17.615 | 17.615–17.615 | n/a |
| frame_start_to_submit mean | 16.393 | 16.393–16.393 | n/a |
| frame_start_to_submit p99 | 18.996 | 18.996–18.996 | n/a |
| submit_to_present mean | 11.674 | 11.674–11.674 | n/a |
| submit_to_present p99 | 12.099 | 12.099–12.099 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 28.222 | 30.686 | 31.004 | 31.596 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.70 | 1.70–1.70 | 8 |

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
| bufferStagedBytes | 15998046.009 | 15998046.009–15998046.009 | 36140776 | 4820057544.0 |
| bufferFullReplacements | 13.000 | 13.000–13.000 | 13 | 3900.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 334.1 | 334.1–334.1 |
