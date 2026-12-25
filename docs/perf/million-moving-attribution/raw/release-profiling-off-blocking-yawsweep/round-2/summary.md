| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 9.960 | 9.960–9.960 | n/a |
| frame p95 | 11.750 | 11.750–11.750 | n/a |
| frame p99 | 15.090 | 15.090–15.090 | n/a |
| steady frame avg | 10.110 | 10.110–10.110 | n/a |
| steady frame p95 | 11.760 | 11.760–11.760 | n/a |
| steady frame p99 | 15.090 | 15.090–15.090 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.017 | 0.017–0.017 | n/a |
| frame split RENDER | 0.864 | 0.864–0.864 | n/a |
| frame split GPU | 8.816 | 8.816–8.816 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 0.262 | 0.262–0.262 | n/a |
| GPU frame commandBufferSpans | 8.816 | 8.816–8.816 | n/a |
| GPU frame envelope | 8.816 | 8.816–8.816 | n/a |
| input_to_present mean | 13.865 | 13.865–13.865 | n/a |
| input_to_present p99 | 23.070 | 23.070–23.070 | n/a |
| cursor_to_present mean | 9.939 | 9.939–9.939 | n/a |
| cursor_to_present p99 | 14.907 | 14.907–14.907 | n/a |
| frame_start_to_submit mean | 0.920 | 0.920–0.920 | n/a |
| frame_start_to_submit p99 | 3.009 | 3.009–3.009 | n/a |
| submit_to_present mean | 9.067 | 9.067–9.067 | n/a |
| submit_to_present p99 | 11.884 | 11.884–11.884 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 10.107 | 11.757 | 15.085 | 16.407 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.60 | 0.60–0.60 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (358.800) | 103760 / 0 (296) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | 0.00% (0-3) | 4=27 5=35 6=59 7=54 8=48 9=1 11=1 | 0.0004 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 42.493 | 42.493–42.493 | 43 | 12748.0 |
| bufferStagedBytes | 16312.747 | 16312.747–16312.747 | 16320 | 4893824.0 |
| bufferStagedGpuCopies | 42.493 | 42.493–42.493 | 43 | 12748.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 27.787 | 27.787–27.787 | 28 | 8336.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 4.973 | 4.973–4.973 | 5 | 1492.0 |
| draws | 10.907 | 10.907–10.907 | 11 | 3272.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 746.6 | 746.6–746.6 |
