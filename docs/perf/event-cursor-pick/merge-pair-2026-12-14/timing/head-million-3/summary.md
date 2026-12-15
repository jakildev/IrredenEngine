| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 11.460 | 11.460–11.460 | n/a |
| frame p95 | 11.590 | 11.590–11.590 | n/a |
| frame p99 | 11.770 | 11.770–11.770 | n/a |
| steady frame avg | 11.450 | 11.450–11.450 | n/a |
| steady frame p95 | 11.540 | 11.540–11.540 | n/a |
| steady frame p99 | 11.770 | 11.770–11.770 | n/a |
| frame split INPUT | 0.001 | 0.001–0.001 | n/a |
| frame split UPDATE | 0.011 | 0.011–0.011 | n/a |
| frame split RENDER | 0.357 | 0.357–0.357 | n/a |
| frame split GPU | 11.049 | 11.049–11.049 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 0.037 | 0.037–0.037 | n/a |
| GPU frame commandBufferSpans | 11.049 | 11.049–11.049 | n/a |
| GPU frame envelope | 11.049 | 11.049–11.049 | n/a |
| input_to_present mean | 15.058 | 15.058–15.058 | n/a |
| input_to_present p99 | 22.934 | 22.934–22.934 | n/a |
| cursor_to_present mean | 11.474 | 11.474–11.474 | n/a |
| cursor_to_present p99 | 11.781 | 11.781–11.781 | n/a |
| frame_start_to_submit mean | 0.427 | 0.427–0.427 | n/a |
| frame_start_to_submit p99 | 0.714 | 0.714–0.714 | n/a |
| submit_to_present mean | 11.111 | 11.111–11.111 | n/a |
| submit_to_present p99 | 11.438 | 11.438–11.438 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 11.450 | 11.539 | 11.768 | 12.150 |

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
| bufferStagedPatches | 5.991 | 5.991–5.991 | 8 | 1800.0 |
| bufferStagedBytes | 729084.249 | 729084.249–729084.249 | 2128572 | 222210136.0 |
| bufferFullReplacements | 14.569 | 14.569–14.569 | 19 | 4369.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 334.1 | 334.1–334.1 |
