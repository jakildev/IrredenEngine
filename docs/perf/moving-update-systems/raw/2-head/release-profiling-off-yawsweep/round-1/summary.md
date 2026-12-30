| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 10.790 | 10.790–10.790 | n/a |
| frame p95 | 12.520 | 12.520–12.520 | n/a |
| frame p99 | 13.210 | 13.210–13.210 | n/a |
| steady frame avg | 11.070 | 11.070–11.070 | n/a |
| steady frame p95 | 12.600 | 12.600–12.600 | n/a |
| steady frame p99 | 13.210 | 13.210–13.210 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.015 | 0.015–0.015 | n/a |
| frame split RENDER | 3.738 | 3.738–3.738 | n/a |
| frame split GPU | 8.769 | 8.769–8.769 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -1.736 | -1.736–-1.736 | n/a |
| GPU frame commandBufferSpans | 8.769 | 8.769–8.769 | n/a |
| GPU frame envelope | 8.769 | 8.769–8.769 | n/a |
| input_to_present mean | 16.901 | 16.901–16.901 | n/a |
| input_to_present p99 | 27.609 | 27.609–27.609 | n/a |
| cursor_to_present mean | 13.173 | 13.173–13.173 | n/a |
| cursor_to_present p99 | 18.568 | 18.568–18.568 | n/a |
| frame_start_to_submit mean | 3.937 | 3.937–3.937 | n/a |
| frame_start_to_submit p99 | 6.707 | 6.707–6.707 | n/a |
| submit_to_present mean | 9.270 | 9.270–9.270 | n/a |
| submit_to_present p99 | 11.898 | 11.898–11.898 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 11.067 | 12.605 | 13.211 | 16.449 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.60 | 0.60–0.60 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (358.800) | 103760 / 0 (296) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 9=225 | 0.0002 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 42.876 | 42.876–42.876 | 46 | 12858.0 |
| bufferStagedBytes | 306922.880 | 306922.880–306922.880 | 2129116 | 89249384.0 |
| bufferStagedGpuCopies | 42.876 | 42.876–42.876 | 46 | 12858.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 28.413 | 28.413–28.413 | 35 | 8508.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 4.973 | 4.973–4.973 | 5 | 1492.0 |
| draws | 10.907 | 10.907–10.907 | 11 | 3272.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 746.6 | 746.6–746.6 |
