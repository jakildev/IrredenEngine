| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 14.850 | 14.850–14.850 | n/a |
| frame p95 | 16.220 | 16.220–16.220 | n/a |
| frame p99 | 206.310 | 206.310–206.310 | n/a |
| steady frame avg | 15.650 | 15.650–15.650 | n/a |
| steady frame p95 | 17.010 | 17.010–17.010 | n/a |
| steady frame p99 | 206.310 | 206.310–206.310 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.026 | 0.026–0.026 | n/a |
| frame split RENDER | 4.070 | 4.070–4.070 | n/a |
| frame split GPU | 10.669 | 10.669–10.669 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 0.088 | 0.088–0.088 | n/a |
| GPU frame commandBufferSpans | 10.669 | 10.669–10.669 | n/a |
| GPU frame envelope | 10.669 | 10.669–10.669 | n/a |
| input_to_present mean | 23.290 | 23.290–23.290 | n/a |
| input_to_present p99 | 216.499 | 216.499–216.499 | n/a |
| cursor_to_present mean | 20.438 | 20.438–20.438 | n/a |
| cursor_to_present p99 | 214.572 | 214.572–214.572 | n/a |
| frame_start_to_submit mean | 6.846 | 6.846–6.846 | n/a |
| frame_start_to_submit p99 | 198.143 | 198.143–198.143 | n/a |
| submit_to_present mean | 13.655 | 13.655–13.655 | n/a |
| submit_to_present p99 | 206.136 | 206.136–206.136 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 15.651 | 17.009 | 206.309 | 212.827 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.80 | 0.80–0.80 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 8.89% (0-3) | 0=7 1=4 2=3 3=6 9=56 10=26 12=53 13=70 | 0.0003 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 5.040 | 5.040–5.040 | 8 | 1511.0 |
| bufferStagedBytes | 43946.613 | 43946.613–43946.613 | 2128572 | 13168356.0 |
| bufferStagedGpuCopies | 5.040 | 5.040–5.040 | 8 | 1511.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 13.080 | 13.080–13.080 | 19 | 3918.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 313.1 | 313.1–313.1 |
