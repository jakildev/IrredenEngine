| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 12.320 | 12.320–12.320 | n/a |
| frame p95 | 13.430 | 13.430–13.430 | n/a |
| frame p99 | 14.150 | 14.150–14.150 | n/a |
| steady frame avg | 12.290 | 12.290–12.290 | n/a |
| steady frame p95 | 13.430 | 13.430–13.430 | n/a |
| steady frame p99 | 13.750 | 13.750–13.750 | n/a |
| frame split INPUT | 0.006 | 0.006–0.006 | n/a |
| frame split UPDATE | 0.061 | 0.061–0.061 | n/a |
| frame split RENDER | 1.782 | 1.782–1.782 | n/a |
| frame split GPU | 11.192 | 11.192–11.192 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -0.720 | -0.720–-0.720 | n/a |
| GPU frame commandBufferSpans | 11.192 | 11.192–11.192 | n/a |
| GPU frame envelope | 11.192 | 11.192–11.192 | n/a |
| input_to_present mean | 16.500 | 16.500–16.500 | n/a |
| input_to_present p99 | 27.839 | 27.839–27.839 | n/a |
| cursor_to_present mean | 13.239 | 13.239–13.239 | n/a |
| cursor_to_present p99 | 15.060 | 15.060–15.060 | n/a |
| frame_start_to_submit mean | 2.012 | 2.012–2.012 | n/a |
| frame_start_to_submit p99 | 3.684 | 3.684–3.684 | n/a |
| submit_to_present mean | 11.398 | 11.398–11.398 | n/a |
| submit_to_present p99 | 12.215 | 12.215–12.215 | n/a |
| presented_drawable_wait mean | 0.054 | 0.054–0.054 | n/a |
| presented_drawable_wait p99 | 0.117 | 0.117–0.117 | n/a |
| frame_cpu_work mean | 1.957 | 1.957–1.957 | n/a |
| frame_cpu_work p99 | 3.622 | 3.622–3.622 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 12.292 | 13.432 | 13.746 | 14.881 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.70 | 0.70–0.70 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | 0.0064 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 7.013 | 7.013–7.013 | 8 | 2096.0 |
| bufferStagedBytes | 1617333.493 | 1617333.493–1617333.493 | 2128572 | 483009112.0 |
| bufferFullReplacements | 15.471 | 15.471–15.471 | 19 | 4613.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 361.7 | 361.7–361.7 |
