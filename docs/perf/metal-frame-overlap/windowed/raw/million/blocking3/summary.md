| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 11.600 | 11.600–11.600 | n/a |
| frame p95 | 11.760 | 11.760–11.760 | n/a |
| frame p99 | 11.880 | 11.880–11.880 | n/a |
| steady frame avg | 11.590 | 11.590–11.590 | n/a |
| steady frame p95 | 11.720 | 11.720–11.720 | n/a |
| steady frame p99 | 11.810 | 11.810–11.810 | n/a |
| frame split INPUT | 0.001 | 0.001–0.001 | n/a |
| frame split UPDATE | 0.013 | 0.013–0.013 | n/a |
| frame split RENDER | 0.389 | 0.389–0.389 | n/a |
| frame split GPU | 11.008 | 11.008–11.008 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 0.188 | 0.188–0.188 | n/a |
| GPU frame commandBufferSpans | 11.008 | 11.008–11.008 | n/a |
| GPU frame envelope | 11.008 | 11.008–11.008 | n/a |
| input_to_present mean | 15.009 | 15.009–15.009 | n/a |
| input_to_present p99 | 23.237 | 23.237–23.237 | n/a |
| cursor_to_present mean | 11.471 | 11.471–11.471 | n/a |
| cursor_to_present p99 | 11.626 | 11.626–11.626 | n/a |
| frame_start_to_submit mean | 0.423 | 0.423–0.423 | n/a |
| frame_start_to_submit p99 | 0.520 | 0.520–0.520 | n/a |
| submit_to_present mean | 11.074 | 11.074–11.074 | n/a |
| submit_to_present p99 | 11.212 | 11.212–11.212 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 11.587 | 11.716 | 11.809 | 11.976 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.70 | 0.70–0.70 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 224 / 225 | 0 | 0.0003 |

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
