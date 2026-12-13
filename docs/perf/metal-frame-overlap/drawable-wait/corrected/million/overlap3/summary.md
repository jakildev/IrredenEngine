| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 11.670 | 11.670–11.670 | n/a |
| frame p95 | 11.860 | 11.860–11.860 | n/a |
| frame p99 | 11.990 | 11.990–11.990 | n/a |
| steady frame avg | 11.690 | 11.690–11.690 | n/a |
| steady frame p95 | 11.870 | 11.870–11.870 | n/a |
| steady frame p99 | 11.910 | 11.910–11.910 | n/a |
| frame split INPUT | 0.002 | 0.002–0.002 | n/a |
| frame split UPDATE | 0.016 | 0.016–0.016 | n/a |
| frame split RENDER | 0.457 | 0.457–0.457 | n/a |
| frame split GPU | 11.137 | 11.137–11.137 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 0.057 | 0.057–0.057 | n/a |
| GPU frame commandBufferSpans | 11.137 | 11.137–11.137 | n/a |
| GPU frame envelope | 11.137 | 11.137–11.137 | n/a |
| input_to_present mean | 15.199 | 15.199–15.199 | n/a |
| input_to_present p99 | 23.754 | 23.754–23.754 | n/a |
| cursor_to_present mean | 11.694 | 11.694–11.694 | n/a |
| cursor_to_present p99 | 12.084 | 12.084–12.084 | n/a |
| frame_start_to_submit mean | 0.588 | 0.588–0.588 | n/a |
| frame_start_to_submit p99 | 0.823 | 0.823–0.823 | n/a |
| submit_to_present mean | 11.216 | 11.216–11.216 | n/a |
| submit_to_present p99 | 11.519 | 11.519–11.519 | n/a |
| presented_drawable_wait mean | 0.014 | 0.014–0.014 | n/a |
| presented_drawable_wait p99 | 0.037 | 0.037–0.037 | n/a |
| frame_cpu_work mean | 0.574 | 0.574–0.574 | n/a |
| frame_cpu_work p99 | 0.802 | 0.802–0.802 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 11.687 | 11.872 | 11.913 | 12.594 |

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
| bufferStagedPatches | 5.453 | 5.453–5.453 | 8 | 1677.0 |
| bufferStagedBytes | 408497.600 | 408497.600–408497.600 | 2128572 | 152112796.0 |
| bufferFullReplacements | 13.404 | 13.404–13.404 | 19 | 4086.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 361.7 | 361.7–361.7 |
