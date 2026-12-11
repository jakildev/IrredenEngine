| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 25.650 | 25.650–25.650 | n/a |
| frame p95 | 27.630 | 27.630–27.630 | n/a |
| frame p99 | 32.180 | 32.180–32.180 | n/a |
| steady frame avg | 24.590 | 24.590–24.590 | n/a |
| steady frame p95 | 27.550 | 27.550–27.550 | n/a |
| steady frame p99 | 27.830 | 27.830–27.830 | n/a |
| frame split INPUT | 0.003 | 0.003–0.003 | n/a |
| frame split UPDATE | 7.726 | 7.726–7.726 | n/a |
| frame split RENDER | 5.181 | 5.181–5.181 | n/a |
| frame split GPU | 11.236 | 11.236–11.236 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 1.502 | 1.502–1.502 | n/a |
| GPU frame commandBufferSpans | 11.236 | 11.236–11.236 | n/a |
| GPU frame envelope | 11.236 | 11.236–11.236 | n/a |
| input_to_present mean | 21.938 | 21.938–21.938 | n/a |
| input_to_present p99 | 22.455 | 22.455–22.455 | n/a |
| cursor_to_present mean | 16.814 | 16.814–16.814 | n/a |
| cursor_to_present p99 | 17.245 | 17.245–17.245 | n/a |
| frame_start_to_submit mean | 12.751 | 12.751–12.751 | n/a |
| frame_start_to_submit p99 | 15.887 | 15.887–15.887 | n/a |
| submit_to_present mean | 11.681 | 11.681–11.681 | n/a |
| submit_to_present p99 | 12.114 | 12.114–12.114 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 24.590 | 27.552 | 27.834 | 27.907 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.50 | 1.50–1.50 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | 0.0019 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 3 | 5.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 41943040 | 62914560.0 |
| bufferStagedPatches | 6.000 | 6.000–6.000 | 9 | 1803.0 |
| bufferStagedBytes | 15995861.120 | 15995861.120–15995861.120 | 36140776 | 4819815800.0 |
| bufferFullReplacements | 13.000 | 13.000–13.000 | 13 | 3900.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 334.1 | 334.1–334.1 |
