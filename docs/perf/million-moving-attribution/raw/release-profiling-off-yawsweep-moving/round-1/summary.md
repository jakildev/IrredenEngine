| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 24.530 | 24.530–24.530 | n/a |
| frame p95 | 30.140 | 30.140–30.140 | n/a |
| frame p99 | 49.240 | 49.240–49.240 | n/a |
| steady frame avg | 23.640 | 23.640–23.640 | n/a |
| steady frame p95 | 29.920 | 29.920–29.920 | n/a |
| steady frame p99 | 32.890 | 32.890–32.890 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 8.880 | 8.880–8.880 | n/a |
| frame split RENDER | 5.320 | 5.320–5.320 | n/a |
| frame split GPU | 8.778 | 8.778–8.778 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 1.552 | 1.552–1.552 | n/a |
| GPU frame commandBufferSpans | 8.778 | 8.778–8.778 | n/a |
| GPU frame envelope | 8.778 | 8.778–8.778 | n/a |
| input_to_present mean | 20.758 | 20.758–20.758 | n/a |
| input_to_present p99 | 25.561 | 25.561–25.561 | n/a |
| cursor_to_present mean | 14.572 | 14.572–14.572 | n/a |
| cursor_to_present p99 | 18.869 | 18.869–18.869 | n/a |
| frame_start_to_submit mean | 14.115 | 14.115–14.115 | n/a |
| frame_start_to_submit p99 | 22.031 | 22.031–22.031 | n/a |
| submit_to_present mean | 9.402 | 9.402–9.402 | n/a |
| submit_to_present p99 | 13.273 | 13.273–13.273 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 23.641 | 29.919 | 32.895 | 44.551 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.40 | 1.40–1.40 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (358.800) | 84970 / 0 (295) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | 0.00% (0-3) | 4=44 5=48 6=47 7=44 8=40 11=1 13=1 | 0.0004 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 3 | 6.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 41943040 | 67108864.0 |
| bufferStagedPatches | 43.493 | 43.493–43.493 | 44 | 13051.0 |
| bufferStagedBytes | 15923420.444 | 15923420.444–15923420.444 | 36140776 | 4781942328.0 |
| bufferStagedGpuCopies | 44.676 | 44.676–44.676 | 59 | 13584.0 |
| bufferStagedIndexBytes | 444347.733 | 444347.733–444347.733 | 3916032 | 211466500.0 |
| bufferFullReplacements | 27.787 | 27.787–27.787 | 28 | 8336.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 4.973 | 4.973–4.973 | 5 | 1492.0 |
| draws | 10.907 | 10.907–10.907 | 11 | 3272.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 766.6 | 766.6–766.6 |
