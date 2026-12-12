| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 27.040 | 27.040–27.040 | n/a |
| frame p95 | 28.870 | 28.870–28.870 | n/a |
| frame p99 | 39.920 | 39.920–39.920 | n/a |
| steady frame avg | 25.900 | 25.900–25.900 | n/a |
| steady frame p95 | 28.810 | 28.810–28.810 | n/a |
| steady frame p99 | 28.870 | 28.870–28.870 | n/a |
| frame split INPUT | 0.003 | 0.003–0.003 | n/a |
| frame split UPDATE | 8.998 | 8.998–8.998 | n/a |
| frame split RENDER | 5.279 | 5.279–5.279 | n/a |
| frame split GPU | 11.237 | 11.237–11.237 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 1.527 | 1.527–1.527 | n/a |
| GPU frame commandBufferSpans | 11.237 | 11.237–11.237 | n/a |
| GPU frame envelope | 11.237 | 11.237–11.237 | n/a |
| input_to_present mean | 22.558 | 22.558–22.558 | n/a |
| input_to_present p99 | 23.020 | 23.020–23.020 | n/a |
| cursor_to_present mean | 16.926 | 16.926–16.926 | n/a |
| cursor_to_present p99 | 17.378 | 17.378–17.378 | n/a |
| frame_start_to_submit mean | 14.043 | 14.043–14.043 | n/a |
| frame_start_to_submit p99 | 16.813 | 16.813–16.813 | n/a |
| submit_to_present mean | 11.700 | 11.700–11.700 | n/a |
| submit_to_present p99 | 12.129 | 12.129–12.129 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 25.899 | 28.805 | 28.871 | 28.914 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.60 | 1.60–1.60 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | 0.0012 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 3 | 5.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 41943040 | 62914560.0 |
| bufferStagedPatches | 6.000 | 6.000–6.000 | 9 | 1803.0 |
| bufferStagedBytes | 15996207.076 | 15996207.076–15996207.076 | 36140776 | 4819795336.0 |
| bufferFullReplacements | 13.000 | 13.000–13.000 | 13 | 3900.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 334.1 | 334.1–334.1 |
