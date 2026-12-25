| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 26.090 | 26.090–26.090 | n/a |
| frame p95 | 28.650 | 28.650–28.650 | n/a |
| frame p99 | 31.860 | 31.860–31.860 | n/a |
| steady frame avg | 25.120 | 25.120–25.120 | n/a |
| steady frame p95 | 28.630 | 28.630–28.630 | n/a |
| steady frame p99 | 29.590 | 29.590–29.590 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 7.974 | 7.974–7.974 | n/a |
| frame split RENDER | 5.463 | 5.463–5.463 | n/a |
| frame split GPU | 11.110 | 11.110–11.110 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 1.545 | 1.545–1.545 | n/a |
| GPU frame commandBufferSpans | 11.110 | 11.110–11.110 | n/a |
| GPU frame envelope | 11.110 | 11.110–11.110 | n/a |
| input_to_present mean | 22.261 | 22.261–22.261 | n/a |
| input_to_present p99 | 23.684 | 23.684–23.684 | n/a |
| cursor_to_present mean | 17.020 | 17.020–17.020 | n/a |
| cursor_to_present p99 | 17.801 | 17.801–17.801 | n/a |
| frame_start_to_submit mean | 13.385 | 13.385–13.385 | n/a |
| frame_start_to_submit p99 | 17.476 | 17.476–17.476 | n/a |
| submit_to_present mean | 11.600 | 11.600–11.600 | n/a |
| submit_to_present p99 | 12.053 | 12.053–12.053 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 25.115 | 28.628 | 29.587 | 29.978 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.50 | 1.50–1.50 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | 0.00% (0-3) | 4=49 5=54 6=43 7=35 8=43 9=1 | 0.0006 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 3 | 5.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 41943040 | 62914560.0 |
| bufferStagedPatches | 6.000 | 6.000–6.000 | 9 | 1803.0 |
| bufferStagedBytes | 15995751.964 | 15995751.964–15995751.964 | 36140776 | 4819787144.0 |
| bufferStagedGpuCopies | 9.582 | 9.582–9.582 | 12 | 2669.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 13.000 | 13.000–13.000 | 13 | 3900.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 335.6 | 335.6–335.6 |
