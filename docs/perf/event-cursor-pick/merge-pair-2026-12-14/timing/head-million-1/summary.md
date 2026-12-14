| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 11.530 | 11.530–11.530 | n/a |
| frame p95 | 11.780 | 11.780–11.780 | n/a |
| frame p99 | 12.110 | 12.110–12.110 | n/a |
| steady frame avg | 11.520 | 11.520–11.520 | n/a |
| steady frame p95 | 11.780 | 11.780–11.780 | n/a |
| steady frame p99 | 11.970 | 11.970–11.970 | n/a |
| frame split INPUT | 0.001 | 0.001–0.001 | n/a |
| frame split UPDATE | 0.014 | 0.014–0.014 | n/a |
| frame split RENDER | 0.441 | 0.441–0.441 | n/a |
| frame split GPU | 11.049 | 11.049–11.049 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 0.029 | 0.029–0.029 | n/a |
| GPU frame commandBufferSpans | 11.049 | 11.049–11.049 | n/a |
| GPU frame envelope | 11.049 | 11.049–11.049 | n/a |
| input_to_present mean | 15.125 | 15.125–15.125 | n/a |
| input_to_present p99 | 23.636 | 23.636–23.636 | n/a |
| cursor_to_present mean | 11.565 | 11.565–11.565 | n/a |
| cursor_to_present p99 | 12.333 | 12.333–12.333 | n/a |
| frame_start_to_submit mean | 0.526 | 0.526–0.526 | n/a |
| frame_start_to_submit p99 | 1.127 | 1.127–1.127 | n/a |
| submit_to_present mean | 11.123 | 11.123–11.123 | n/a |
| submit_to_present p99 | 11.416 | 11.416–11.416 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 11.521 | 11.778 | 11.965 | 12.111 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.70 | 0.70–0.70 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | 0.0001 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 6.009 | 6.009–6.009 | 8 | 1788.0 |
| bufferStagedBytes | 802816.729 | 802816.729–802816.729 | 2128572 | 230286248.0 |
| bufferFullReplacements | 14.311 | 14.311–14.311 | 19 | 4264.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 334.1 | 334.1–334.1 |
