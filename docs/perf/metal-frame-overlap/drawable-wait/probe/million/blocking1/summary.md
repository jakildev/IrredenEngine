| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 11.820 | 11.820–11.820 | n/a |
| frame p95 | 12.140 | 12.140–12.140 | n/a |
| frame p99 | 12.350 | 12.350–12.350 | n/a |
| steady frame avg | 11.790 | 11.790–11.790 | n/a |
| steady frame p95 | 12.040 | 12.040–12.040 | n/a |
| steady frame p99 | 12.170 | 12.170–12.170 | n/a |
| frame split INPUT | 0.001 | 0.001–0.001 | n/a |
| frame split UPDATE | 0.016 | 0.016–0.016 | n/a |
| frame split RENDER | 0.399 | 0.399–0.399 | n/a |
| frame split GPU | 11.155 | 11.155–11.155 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 0.248 | 0.248–0.248 | n/a |
| GPU frame commandBufferSpans | 11.155 | 11.155–11.155 | n/a |
| GPU frame envelope | 11.155 | 11.155–11.155 | n/a |
| input_to_present mean | 15.065 | 15.065–15.065 | n/a |
| input_to_present p99 | 23.768 | 23.768–23.768 | n/a |
| cursor_to_present mean | 11.619 | 11.619–11.619 | n/a |
| cursor_to_present p99 | 11.980 | 11.980–11.980 | n/a |
| frame_start_to_submit mean | 0.430 | 0.430–0.430 | n/a |
| frame_start_to_submit p99 | 0.708 | 0.708–0.708 | n/a |
| submit_to_present mean | 11.226 | 11.226–11.226 | n/a |
| submit_to_present p99 | 11.530 | 11.530–11.530 | n/a |
| presented_drawable_wait mean | 0.010 | 0.010–0.010 | n/a |
| presented_drawable_wait p99 | 0.022 | 0.022–0.022 | n/a |
| frame_cpu_work mean | 0.420 | 0.420–0.420 | n/a |
| frame_cpu_work p99 | 0.691 | 0.691–0.691 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 11.790 | 12.042 | 12.167 | 12.543 |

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
| sampled at each frame end | 361.7 | 361.7–361.7 |
