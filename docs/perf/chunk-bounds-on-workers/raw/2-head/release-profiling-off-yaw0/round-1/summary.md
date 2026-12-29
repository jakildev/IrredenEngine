| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 12.080 | 12.080–12.080 | n/a |
| frame p95 | 12.320 | 12.320–12.320 | n/a |
| frame p99 | 12.570 | 12.570–12.570 | n/a |
| steady frame avg | 12.110 | 12.110–12.110 | n/a |
| steady frame p95 | 12.350 | 12.350–12.350 | n/a |
| steady frame p99 | 12.570 | 12.570–12.570 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.017 | 0.017–0.017 | n/a |
| frame split RENDER | 2.068 | 2.068–2.068 | n/a |
| frame split GPU | 11.075 | 11.075–11.075 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -1.085 | -1.085–-1.085 | n/a |
| GPU frame commandBufferSpans | 11.075 | 11.075–11.075 | n/a |
| GPU frame envelope | 11.075 | 11.075–11.075 | n/a |
| input_to_present mean | 16.527 | 16.527–16.527 | n/a |
| input_to_present p99 | 25.884 | 25.884–25.884 | n/a |
| cursor_to_present mean | 13.228 | 13.228–13.228 | n/a |
| cursor_to_present p99 | 13.872 | 13.872–13.872 | n/a |
| frame_start_to_submit mean | 2.126 | 2.126–2.126 | n/a |
| frame_start_to_submit p99 | 2.634 | 2.634–2.634 | n/a |
| submit_to_present mean | 11.150 | 11.150–11.150 | n/a |
| submit_to_present p99 | 11.502 | 11.502–11.502 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 12.107 | 12.352 | 12.574 | 12.726 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.70 | 0.70–0.70 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 4=11 5=19 6=23 7=18 8=24 9=81 10=31 11=10 12=7 13=1 | 0.0003 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 5.000 | 5.000–5.000 | 8 | 1503.0 |
| bufferStagedBytes | 15776.000 | 15776.000–15776.000 | 2128572 | 6845596.0 |
| bufferStagedGpuCopies | 5.000 | 5.000–5.000 | 8 | 1503.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 13.000 | 13.000–13.000 | 17 | 3904.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 319.6 | 319.6–319.6 |
