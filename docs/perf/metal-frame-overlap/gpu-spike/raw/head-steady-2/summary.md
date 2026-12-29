| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 12.630 | 12.630–12.630 | n/a |
| frame p95 | 14.810 | 14.810–14.810 | n/a |
| frame p99 | 15.680 | 15.680–15.680 | n/a |
| steady frame avg | 12.440 | 12.440–12.440 | n/a |
| steady frame p95 | 13.980 | 13.980–13.980 | n/a |
| steady frame p99 | 15.680 | 15.680–15.680 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.022 | 0.022–0.022 | n/a |
| frame split RENDER | 3.715 | 3.715–3.715 | n/a |
| frame split GPU | 10.658 | 10.658–10.658 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -1.765 | -1.765–-1.765 | n/a |
| GPU frame commandBufferSpans | 10.658 | 10.658–10.658 | n/a |
| GPU frame envelope | 10.658 | 10.658–10.658 | n/a |
| input_to_present mean | 17.412 | 17.412–17.412 | n/a |
| input_to_present p99 | 30.175 | 30.175–30.175 | n/a |
| cursor_to_present mean | 14.296 | 14.296–14.296 | n/a |
| cursor_to_present p99 | 18.559 | 18.559–18.559 | n/a |
| frame_start_to_submit mean | 3.428 | 3.428–3.428 | n/a |
| frame_start_to_submit p99 | 7.023 | 7.023–7.023 | n/a |
| submit_to_present mean | 10.919 | 10.919–10.919 | n/a |
| submit_to_present p99 | 11.717 | 11.717–11.717 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 12.442 | 13.984 | 15.680 | 16.026 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.80 | 0.80–0.80 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.89% (0-3) | 0=1 3=1 9=106 10=81 11=10 12=26 | 0.0002 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 5.067 | 5.067–5.067 | 8 | 1515.0 |
| bufferStagedBytes | 71908.853 | 71908.853–71908.853 | 2128572 | 17362692.0 |
| bufferStagedGpuCopies | 5.067 | 5.067–5.067 | 8 | 1515.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 13.071 | 13.071–13.071 | 18 | 3916.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 313.1 | 313.1–313.1 |
