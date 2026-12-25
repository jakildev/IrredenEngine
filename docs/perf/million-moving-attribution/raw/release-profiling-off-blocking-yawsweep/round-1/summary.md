| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 10.110 | 10.110–10.110 | n/a |
| frame p95 | 11.920 | 11.920–11.920 | n/a |
| frame p99 | 14.690 | 14.690–14.690 | n/a |
| steady frame avg | 10.310 | 10.310–10.310 | n/a |
| steady frame p95 | 12.150 | 12.150–12.150 | n/a |
| steady frame p99 | 14.390 | 14.390–14.390 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.017 | 0.017–0.017 | n/a |
| frame split RENDER | 0.879 | 0.879–0.879 | n/a |
| frame split GPU | 8.944 | 8.944–8.944 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 0.267 | 0.267–0.267 | n/a |
| GPU frame commandBufferSpans | 8.944 | 8.944–8.944 | n/a |
| GPU frame envelope | 8.944 | 8.944–8.944 | n/a |
| input_to_present mean | 14.003 | 14.003–14.003 | n/a |
| input_to_present p99 | 23.105 | 23.105–23.105 | n/a |
| cursor_to_present mean | 10.124 | 10.124–10.124 | n/a |
| cursor_to_present p99 | 14.167 | 14.167–14.167 | n/a |
| frame_start_to_submit mean | 0.950 | 0.950–0.950 | n/a |
| frame_start_to_submit p99 | 3.054 | 3.054–3.054 | n/a |
| submit_to_present mean | 9.228 | 9.228–9.228 | n/a |
| submit_to_present p99 | 12.005 | 12.005–12.005 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 10.306 | 12.150 | 14.385 | 16.500 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.60 | 0.60–0.60 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (358.800) | 103760 / 0 (296) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | 0.00% (0-3) | 4=51 5=43 6=42 7=41 8=47 9=1 | 0.0004 |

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
