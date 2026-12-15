| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 11.600 | 11.600–11.600 | n/a |
| frame p95 | 11.730 | 11.730–11.730 | n/a |
| frame p99 | 11.920 | 11.920–11.920 | n/a |
| steady frame avg | 11.610 | 11.610–11.610 | n/a |
| steady frame p95 | 11.720 | 11.720–11.720 | n/a |
| steady frame p99 | 11.890 | 11.890–11.890 | n/a |
| frame split INPUT | 0.001 | 0.001–0.001 | n/a |
| frame split UPDATE | 0.014 | 0.014–0.014 | n/a |
| frame split RENDER | 0.403 | 0.403–0.403 | n/a |
| frame split GPU | 11.145 | 11.145–11.145 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 0.041 | 0.041–0.041 | n/a |
| GPU frame commandBufferSpans | 11.145 | 11.145–11.145 | n/a |
| GPU frame envelope | 11.145 | 11.145–11.145 | n/a |
| input_to_present mean | 15.156 | 15.156–15.156 | n/a |
| input_to_present p99 | 23.407 | 23.407–23.407 | n/a |
| cursor_to_present mean | 11.630 | 11.630–11.630 | n/a |
| cursor_to_present p99 | 11.909 | 11.909–11.909 | n/a |
| frame_start_to_submit mean | 0.498 | 0.498–0.498 | n/a |
| frame_start_to_submit p99 | 0.786 | 0.786–0.786 | n/a |
| submit_to_present mean | 11.215 | 11.215–11.215 | n/a |
| submit_to_present p99 | 11.468 | 11.468–11.468 | n/a |
| presented_drawable_wait mean | 0.009 | 0.009–0.009 | n/a |
| presented_drawable_wait p99 | 0.018 | 0.018–0.018 | n/a |
| frame_cpu_work mean | 0.489 | 0.489–0.489 | n/a |
| frame_cpu_work p99 | 0.775 | 0.775–0.775 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 11.605 | 11.716 | 11.887 | 11.972 |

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
| bufferStagedPatches | 5.564 | 5.564–5.564 | 8 | 1680.0 |
| bufferStagedBytes | 492870.524 | 492870.524–492870.524 | 2128572 | 154225592.0 |
| bufferFullReplacements | 13.484 | 13.484–13.484 | 19 | 4071.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 361.7 | 361.7–361.7 |
