| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 10.310 | 10.310–10.310 | n/a |
| frame p95 | 11.890 | 11.890–11.890 | n/a |
| frame p99 | 13.380 | 13.380–13.380 | n/a |
| steady frame avg | 10.530 | 10.530–10.530 | n/a |
| steady frame p95 | 11.900 | 11.900–11.900 | n/a |
| steady frame p99 | 13.380 | 13.380–13.380 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.011 | 0.011–0.011 | n/a |
| frame split RENDER | 2.839 | 2.839–2.839 | n/a |
| frame split GPU | 8.799 | 8.799–8.799 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -1.335 | -1.335–-1.335 | n/a |
| GPU frame commandBufferSpans | 8.799 | 8.799–8.799 | n/a |
| GPU frame envelope | 8.799 | 8.799–8.799 | n/a |
| input_to_present mean | 15.929 | 15.929–15.929 | n/a |
| input_to_present p99 | 26.872 | 26.872–26.872 | n/a |
| cursor_to_present mean | 12.088 | 12.088–12.088 | n/a |
| cursor_to_present p99 | 17.391 | 17.391–17.391 | n/a |
| frame_start_to_submit mean | 2.947 | 2.947–2.947 | n/a |
| frame_start_to_submit p99 | 5.653 | 5.653–5.653 | n/a |
| submit_to_present mean | 9.166 | 9.166–9.166 | n/a |
| submit_to_present p99 | 12.561 | 12.561–12.561 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 10.525 | 11.901 | 13.384 | 13.582 |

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
| bufferStagedPatches | 42.978 | 42.978–42.978 | 46 | 12882.0 |
| bufferStagedBytes | 400338.720 | 400338.720–400338.720 | 2129116 | 112349488.0 |
| bufferStagedGpuCopies | 42.978 | 42.978–42.978 | 46 | 12882.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 28.569 | 28.569–28.569 | 35 | 8548.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 4.973 | 4.973–4.973 | 5 | 1492.0 |
| draws | 10.907 | 10.907–10.907 | 11 | 3272.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 746.6 | 746.6–746.6 |
