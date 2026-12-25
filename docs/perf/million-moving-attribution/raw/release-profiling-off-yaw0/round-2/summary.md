| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 11.530 | 11.530–11.530 | n/a |
| frame p95 | 11.780 | 11.780–11.780 | n/a |
| frame p99 | 11.850 | 11.850–11.850 | n/a |
| steady frame avg | 11.590 | 11.590–11.590 | n/a |
| steady frame p95 | 11.790 | 11.790–11.790 | n/a |
| steady frame p99 | 11.850 | 11.850–11.850 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.018 | 0.018–0.018 | n/a |
| frame split RENDER | 0.483 | 0.483–0.483 | n/a |
| frame split GPU | 10.975 | 10.975–10.975 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 0.052 | 0.052–0.052 | n/a |
| GPU frame commandBufferSpans | 10.975 | 10.975–10.975 | n/a |
| GPU frame envelope | 10.975 | 10.975–10.975 | n/a |
| input_to_present mean | 15.138 | 15.138–15.138 | n/a |
| input_to_present p99 | 23.687 | 23.687–23.687 | n/a |
| cursor_to_present mean | 11.578 | 11.578–11.578 | n/a |
| cursor_to_present p99 | 12.298 | 12.298–12.298 | n/a |
| frame_start_to_submit mean | 0.642 | 0.642–0.642 | n/a |
| frame_start_to_submit p99 | 0.952 | 0.952–0.952 | n/a |
| submit_to_present mean | 11.065 | 11.065–11.065 | n/a |
| submit_to_present p99 | 11.694 | 11.694–11.694 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 11.587 | 11.791 | 11.847 | 12.178 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.70 | 0.70–0.70 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 4=36 5=54 6=48 7=40 8=46 10=1 | 0.0001 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 5.418 | 5.418–5.418 | 8 | 1619.0 |
| bufferStagedBytes | 398760.107 | 398760.107–398760.107 | 2128572 | 111954044.0 |
| bufferStagedGpuCopies | 5.418 | 5.418–5.418 | 8 | 1619.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 13.329 | 13.329–13.329 | 19 | 4002.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 319.6 | 319.6–319.6 |
