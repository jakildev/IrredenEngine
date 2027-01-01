| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 10.440 | 10.440–10.440 | n/a |
| frame p95 | 12.230 | 12.230–12.230 | n/a |
| frame p99 | 14.890 | 14.890–14.890 | n/a |
| steady frame avg | 10.910 | 10.910–10.910 | n/a |
| steady frame p95 | 12.360 | 12.360–12.360 | n/a |
| steady frame p99 | 14.890 | 14.890–14.890 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.032 | 0.032–0.032 | n/a |
| frame split RENDER | 2.238 | 2.238–2.238 | n/a |
| frame split GPU | 9.072 | 9.072–9.072 | n/a |
| frame split Pacing | 0.002 | 0.002–0.002 | n/a |
| frame split Remainder | -0.904 | -0.904–-0.904 | n/a |
| GPU frame commandBufferSpans | 9.072 | 9.072–9.072 | n/a |
| GPU frame envelope | 9.072 | 9.072–9.072 | n/a |
| input_to_present mean | 16.046 | 16.046–16.046 | n/a |
| input_to_present p99 | 26.266 | 26.266–26.266 | n/a |
| cursor_to_present mean | 12.291 | 12.291–12.291 | n/a |
| cursor_to_present p99 | 17.114 | 17.114–17.114 | n/a |
| frame_start_to_submit mean | 2.810 | 2.810–2.810 | n/a |
| frame_start_to_submit p99 | 6.271 | 6.271–6.271 | n/a |
| submit_to_present mean | 9.574 | 9.574–9.574 | n/a |
| submit_to_present p99 | 11.656 | 11.656–11.656 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 10.912 | 12.356 | 14.887 | 18.121 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.60 | 0.60–0.60 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (358.800) | 103760 / 0 (296) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 76.00% (0-3) | 0=41 1=50 2=42 3=38 9=15 10=7 11=1 12=21 13=10 | 0.0006 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 45.036 | 45.036–45.036 | 46 | 13493.0 |
| bufferStagedBytes | 1947499.804 | 1947499.804–1947499.804 | 2129116 | 568135188.0 |
| bufferStagedGpuCopies | 45.036 | 45.036–45.036 | 46 | 13493.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 31.867 | 31.867–31.867 | 35 | 9584.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 4.973 | 4.973–4.973 | 5 | 1492.0 |
| draws | 10.907 | 10.907–10.907 | 11 | 3272.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 746.6 | 746.6–746.6 |
