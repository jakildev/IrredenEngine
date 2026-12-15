| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 11.820 | 11.820–11.820 | n/a |
| frame p95 | 12.880 | 12.880–12.880 | n/a |
| frame p99 | 13.500 | 13.500–13.500 | n/a |
| steady frame avg | 11.890 | 11.890–11.890 | n/a |
| steady frame p95 | 13.010 | 13.010–13.010 | n/a |
| steady frame p99 | 13.500 | 13.500–13.500 | n/a |
| frame split INPUT | 0.003 | 0.003–0.003 | n/a |
| frame split UPDATE | 0.024 | 0.024–0.024 | n/a |
| frame split RENDER | 0.711 | 0.711–0.711 | n/a |
| frame split GPU | 11.150 | 11.150–11.150 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -0.066 | -0.066–-0.066 | n/a |
| GPU frame commandBufferSpans | 11.150 | 11.150–11.150 | n/a |
| GPU frame envelope | 11.150 | 11.150–11.150 | n/a |
| input_to_present mean | 15.574 | 15.574–15.574 | n/a |
| input_to_present p99 | 26.822 | 26.822–26.822 | n/a |
| cursor_to_present mean | 12.108 | 12.108–12.108 | n/a |
| cursor_to_present p99 | 14.973 | 14.973–14.973 | n/a |
| frame_start_to_submit mean | 0.971 | 0.971–0.971 | n/a |
| frame_start_to_submit p99 | 3.215 | 3.215–3.215 | n/a |
| submit_to_present mean | 11.261 | 11.261–11.261 | n/a |
| submit_to_present p99 | 12.149 | 12.149–12.149 | n/a |
| presented_drawable_wait mean | 0.025 | 0.025–0.025 | n/a |
| presented_drawable_wait p99 | 0.087 | 0.087–0.087 | n/a |
| frame_cpu_work mean | 0.947 | 0.947–0.947 | n/a |
| frame_cpu_work p99 | 3.131 | 3.131–3.131 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 11.894 | 13.011 | 13.495 | 13.664 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.70 | 0.70–0.70 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | 0.0003 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 5.764 | 5.764–5.764 | 8 | 1735.0 |
| bufferStagedBytes | 661269.084 | 661269.084–661269.084 | 2128572 | 202601108.0 |
| bufferFullReplacements | 13.751 | 13.751–13.751 | 19 | 4142.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 361.7 | 361.7–361.7 |
