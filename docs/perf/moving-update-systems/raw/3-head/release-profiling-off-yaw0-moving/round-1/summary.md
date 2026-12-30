| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 18.910 | 18.910–18.910 | n/a |
| frame p95 | 26.160 | 26.160–26.160 | n/a |
| frame p99 | 30.370 | 30.370–30.370 | n/a |
| steady frame avg | 16.550 | 16.550–16.550 | n/a |
| steady frame p95 | 17.150 | 17.150–17.150 | n/a |
| steady frame p99 | 17.450 | 17.450–17.450 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 4.336 | 4.336–4.336 | n/a |
| frame split RENDER | 6.463 | 6.463–6.463 | n/a |
| frame split GPU | 11.431 | 11.431–11.431 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -3.321 | -3.321–-3.321 | n/a |
| GPU frame commandBufferSpans | 11.431 | 11.431–11.431 | n/a |
| GPU frame envelope | 11.431 | 11.431–11.431 | n/a |
| input_to_present mean | 22.389 | 22.389–22.389 | n/a |
| input_to_present p99 | 23.370 | 23.370–23.370 | n/a |
| cursor_to_present mean | 18.370 | 18.370–18.370 | n/a |
| cursor_to_present p99 | 19.396 | 19.396–19.396 | n/a |
| frame_start_to_submit mean | 10.401 | 10.401–10.401 | n/a |
| frame_start_to_submit p99 | 11.242 | 11.242–11.242 | n/a |
| submit_to_present mean | 11.869 | 11.869–11.869 | n/a |
| submit_to_present p99 | 12.417 | 12.417–12.417 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 16.547 | 17.149 | 17.447 | 17.743 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.10 | 1.10–1.10 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 4=21 5=18 6=20 7=19 8=22 9=30 10=26 11=24 12=21 13=24 | 0.0005 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 3 | 5.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 41943040 | 62914560.0 |
| bufferStagedPatches | 6.022 | 6.022–6.022 | 9 | 1808.0 |
| bufferStagedBytes | 16017830.453 | 16017830.453–16017830.453 | 36140776 | 4824832628.0 |
| bufferStagedGpuCopies | 9.067 | 9.067–9.067 | 13 | 2541.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 13.018 | 13.018–13.018 | 15 | 3904.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 335.6 | 335.6–335.6 |
