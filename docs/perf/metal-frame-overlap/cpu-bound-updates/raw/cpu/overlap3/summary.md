| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 10.180 | 10.180–10.180 | n/a |
| frame p95 | 10.830 | 10.830–10.830 | n/a |
| frame p99 | 24.480 | 24.480–24.480 | n/a |
| steady frame avg | 9.740 | 9.740–9.740 | n/a |
| steady frame p95 | 10.810 | 10.810–10.810 | n/a |
| steady frame p99 | 10.990 | 10.990–10.990 | n/a |
| frame split INPUT | 0.001 | 0.001–0.001 | n/a |
| frame split UPDATE | 4.218 | 4.218–4.218 | n/a |
| frame split RENDER | 3.525 | 3.525–3.525 | n/a |
| frame split GPU | 3.959 | 3.959–3.959 | n/a |
| frame split Pacing | 1.805 | 1.805–1.805 | n/a |
| frame split Remainder | -3.330 | -3.330–-3.330 | n/a |
| GPU frame commandBufferSpans | 3.959 | 3.959–3.959 | n/a |
| GPU frame envelope | 3.959 | 3.959–3.959 | n/a |
| input_to_present mean | 16.443 | 16.443–16.443 | n/a |
| input_to_present p99 | 22.415 | 22.415–22.415 | n/a |
| cursor_to_present mean | 8.138 | 8.138–8.138 | n/a |
| cursor_to_present p99 | 11.915 | 11.915–11.915 | n/a |
| frame_start_to_submit mean | 7.897 | 7.897–7.897 | n/a |
| frame_start_to_submit p99 | 10.973 | 10.973–10.973 | n/a |
| submit_to_present mean | 4.248 | 4.248–4.248 | n/a |
| submit_to_present p99 | 6.701 | 6.701–6.701 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 9.739 | 10.809 | 10.986 | 11.237 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.60 | 0.60–0.60 | 5 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.0003 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 1 | 1.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 4194304 | 4194304.0 |
| bufferStagedPatches | 4.836 | 4.836–4.836 | 6 | 1446.0 |
| bufferStagedBytes | 876298.187 | 876298.187–876298.187 | 2097316 | 257996064.0 |
| bufferFullReplacements | 17.787 | 17.787–17.787 | 22 | 5315.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 219.9 | 219.9–219.9 |
