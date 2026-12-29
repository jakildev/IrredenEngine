| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 15.840 | 15.840–15.840 | n/a |
| frame p95 | 18.790 | 18.790–18.790 | n/a |
| frame p99 | 215.880 | 215.880–215.880 | n/a |
| steady frame avg | 16.640 | 16.640–16.640 | n/a |
| steady frame p95 | 19.290 | 19.290–19.290 | n/a |
| steady frame p99 | 215.880 | 215.880–215.880 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.022 | 0.022–0.022 | n/a |
| frame split RENDER | 2.327 | 2.327–2.327 | n/a |
| frame split GPU | 10.768 | 10.768–10.768 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 2.721 | 2.721–2.721 | n/a |
| GPU frame commandBufferSpans | 10.768 | 10.768–10.768 | n/a |
| GPU frame envelope | 10.768 | 10.768–10.768 | n/a |
| input_to_present mean | 18.903 | 18.903–18.903 | n/a |
| input_to_present p99 | 215.736 | 215.736–215.736 | n/a |
| cursor_to_present mean | 16.440 | 16.440–16.440 | n/a |
| cursor_to_present p99 | 215.718 | 215.718–215.718 | n/a |
| frame_start_to_submit mean | 2.520 | 2.520–2.520 | n/a |
| frame_start_to_submit p99 | 11.076 | 11.076–11.076 | n/a |
| submit_to_present mean | 13.978 | 13.978–13.978 | n/a |
| submit_to_present p99 | 213.764 | 213.764–213.764 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 16.644 | 19.294 | 215.885 | 216.740 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.90 | 0.90–0.90 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | 5.78% (0-3) | 0=5 1=3 2=2 3=3 9=93 10=79 11=16 12=14 13=10 | 0.0006 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 5.000 | 5.000–5.000 | 5 | 1500.0 |
| bufferStagedBytes | 15776.000 | 15776.000–15776.000 | 15776 | 4732800.0 |
| bufferStagedGpuCopies | 5.000 | 5.000–5.000 | 5 | 1500.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 13.000 | 13.000–13.000 | 13 | 3900.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 313.1 | 313.1–313.1 |
