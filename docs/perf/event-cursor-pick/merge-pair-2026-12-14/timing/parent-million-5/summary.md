| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 12.340 | 12.340–12.340 | n/a |
| frame p95 | 13.080 | 13.080–13.080 | n/a |
| frame p99 | 13.770 | 13.770–13.770 | n/a |
| steady frame avg | 12.500 | 12.500–12.500 | n/a |
| steady frame p95 | 13.020 | 13.020–13.020 | n/a |
| steady frame p99 | 13.360 | 13.360–13.360 | n/a |
| frame split INPUT | 0.005 | 0.005–0.005 | n/a |
| frame split UPDATE | 0.056 | 0.056–0.056 | n/a |
| frame split RENDER | 2.082 | 2.082–2.082 | n/a |
| frame split GPU | 11.076 | 11.076–11.076 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -0.876 | -0.876–-0.876 | n/a |
| GPU frame commandBufferSpans | 11.076 | 11.076–11.076 | n/a |
| GPU frame envelope | 11.076 | 11.076–11.076 | n/a |
| input_to_present mean | 16.979 | 16.979–16.979 | n/a |
| input_to_present p99 | 27.470 | 27.470–27.470 | n/a |
| cursor_to_present mean | 13.772 | 13.772–13.772 | n/a |
| cursor_to_present p99 | 14.920 | 14.920–14.920 | n/a |
| frame_start_to_submit mean | 2.629 | 2.629–2.629 | n/a |
| frame_start_to_submit p99 | 3.691 | 3.691–3.691 | n/a |
| submit_to_present mean | 11.305 | 11.305–11.305 | n/a |
| submit_to_present p99 | 12.181 | 12.181–12.181 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 12.500 | 13.024 | 13.361 | 17.504 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.70 | 0.70–0.70 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | 0.0004 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 7.307 | 7.307–7.307 | 8 | 2133.0 |
| bufferStagedBytes | 1897372.640 | 1897372.640–1897372.640 | 2128572 | 516641940.0 |
| bufferFullReplacements | 15.427 | 15.427–15.427 | 19 | 4599.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 334.1 | 334.1–334.1 |
