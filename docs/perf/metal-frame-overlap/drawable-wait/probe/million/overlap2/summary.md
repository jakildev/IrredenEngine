| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 11.730 | 11.730–11.730 | n/a |
| frame p95 | 12.580 | 12.580–12.580 | n/a |
| frame p99 | 13.260 | 13.260–13.260 | n/a |
| steady frame avg | 11.780 | 11.780–11.780 | n/a |
| steady frame p95 | 12.620 | 12.620–12.620 | n/a |
| steady frame p99 | 13.260 | 13.260–13.260 | n/a |
| frame split INPUT | 0.003 | 0.003–0.003 | n/a |
| frame split UPDATE | 0.025 | 0.025–0.025 | n/a |
| frame split RENDER | 0.773 | 0.773–0.773 | n/a |
| frame split GPU | 11.158 | 11.158–11.158 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -0.224 | -0.224–-0.224 | n/a |
| GPU frame commandBufferSpans | 11.158 | 11.158–11.158 | n/a |
| GPU frame envelope | 11.158 | 11.158–11.158 | n/a |
| input_to_present mean | 15.562 | 15.562–15.562 | n/a |
| input_to_present p99 | 26.317 | 26.317–26.317 | n/a |
| cursor_to_present mean | 12.120 | 12.120–12.120 | n/a |
| cursor_to_present p99 | 14.562 | 14.562–14.562 | n/a |
| frame_start_to_submit mean | 0.959 | 0.959–0.959 | n/a |
| frame_start_to_submit p99 | 2.890 | 2.890–2.890 | n/a |
| submit_to_present mean | 11.257 | 11.257–11.257 | n/a |
| submit_to_present p99 | 11.990 | 11.990–11.990 | n/a |
| presented_drawable_wait mean | 0.023 | 0.023–0.023 | n/a |
| presented_drawable_wait p99 | 0.091 | 0.091–0.091 | n/a |
| frame_cpu_work mean | 0.936 | 0.936–0.936 | n/a |
| frame_cpu_work p99 | 2.829 | 2.829–2.829 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 11.778 | 12.623 | 13.260 | 13.458 |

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
| bufferStagedPatches | 6.600 | 6.600–6.600 | 8 | 2040.0 |
| bufferStagedBytes | 1243600.676 | 1243600.676–1243600.676 | 2128572 | 416024760.0 |
| bufferFullReplacements | 15.173 | 15.173–15.173 | 19 | 4647.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 361.7 | 361.7–361.7 |
