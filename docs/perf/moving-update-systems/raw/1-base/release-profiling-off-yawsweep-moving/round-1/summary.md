| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 16.450 | 16.450–16.450 | n/a |
| frame p95 | 21.700 | 21.700–21.700 | n/a |
| frame p99 | 35.050 | 35.050–35.050 | n/a |
| steady frame avg | 14.260 | 14.260–14.260 | n/a |
| steady frame p95 | 18.650 | 18.650–18.650 | n/a |
| steady frame p99 | 22.030 | 22.030–22.030 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 4.334 | 4.334–4.334 | n/a |
| frame split RENDER | 4.821 | 4.821–4.821 | n/a |
| frame split GPU | 8.764 | 8.764–8.764 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -1.473 | -1.473–-1.473 | n/a |
| GPU frame commandBufferSpans | 8.764 | 8.764–8.764 | n/a |
| GPU frame envelope | 8.764 | 8.764–8.764 | n/a |
| input_to_present mean | 20.028 | 20.028–20.028 | n/a |
| input_to_present p99 | 30.915 | 30.915–30.915 | n/a |
| cursor_to_present mean | 13.944 | 13.944–13.944 | n/a |
| cursor_to_present p99 | 17.007 | 17.007–17.007 | n/a |
| frame_start_to_submit mean | 8.650 | 8.650–8.650 | n/a |
| frame_start_to_submit p99 | 13.078 | 13.078–13.078 | n/a |
| submit_to_present mean | 9.260 | 9.260–9.260 | n/a |
| submit_to_present p99 | 12.364 | 12.364–12.364 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 14.258 | 18.653 | 22.028 | 23.341 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.00 | 1.00–1.00 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (358.800) | 95297 / 0 (294) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 4=14 5=15 6=29 7=17 8=25 9=28 10=23 11=29 12=22 13=23 | 0.0011 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 3 | 6.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 41943040 | 67108864.0 |
| bufferStagedPatches | 43.951 | 43.951–43.951 | 47 | 13154.0 |
| bufferStagedBytes | 16251761.049 | 16251761.049–16251761.049 | 36140776 | 4855831236.0 |
| bufferStagedGpuCopies | 45.147 | 45.147–45.147 | 62 | 13690.0 |
| bufferStagedIndexBytes | 444347.733 | 444347.733–444347.733 | 3916032 | 211468544.0 |
| bufferFullReplacements | 28.653 | 28.653–28.653 | 35 | 8531.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 4.973 | 4.973–4.973 | 5 | 1492.0 |
| draws | 10.907 | 10.907–10.907 | 11 | 3272.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 766.6 | 766.6–766.6 |
