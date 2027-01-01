| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 21.350 | 21.350–21.350 | n/a |
| frame p95 | 24.530 | 24.530–24.530 | n/a |
| frame p99 | 34.680 | 34.680–34.680 | n/a |
| steady frame avg | 20.440 | 20.440–20.440 | n/a |
| steady frame p95 | 24.530 | 24.530–24.530 | n/a |
| steady frame p99 | 25.100 | 25.100–25.100 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 4.799 | 4.799–4.799 | n/a |
| frame split RENDER | 6.365 | 6.365–6.365 | n/a |
| frame split GPU | 8.724 | 8.724–8.724 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 1.464 | 1.464–1.464 | n/a |
| GPU frame commandBufferSpans | 8.724 | 8.724–8.724 | n/a |
| GPU frame envelope | 8.724 | 8.724–8.724 | n/a |
| input_to_present mean | 19.372 | 19.372–19.372 | n/a |
| input_to_present p99 | 21.616 | 21.616–21.616 | n/a |
| cursor_to_present mean | 15.563 | 15.563–15.563 | n/a |
| cursor_to_present p99 | 17.898 | 17.898–17.898 | n/a |
| frame_start_to_submit mean | 10.912 | 10.912–10.912 | n/a |
| frame_start_to_submit p99 | 14.855 | 14.855–14.855 | n/a |
| submit_to_present mean | 9.364 | 9.364–9.364 | n/a |
| submit_to_present p99 | 11.743 | 11.743–11.743 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 20.436 | 24.533 | 25.096 | 25.583 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.20 | 1.20–1.20 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (358.800) | 90533 / 0 (295) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | 0.00% (0-3) | 4=14 5=22 6=16 7=30 8=33 9=20 10=17 11=28 12=23 13=22 | 0.0003 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 3 | 6.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 41943040 | 67108864.0 |
| bufferStagedPatches | 43.493 | 43.493–43.493 | 44 | 13051.0 |
| bufferStagedBytes | 15923424.569 | 15923424.569–15923424.569 | 36140776 | 4781943240.0 |
| bufferStagedGpuCopies | 44.671 | 44.671–44.671 | 59 | 13583.0 |
| bufferStagedIndexBytes | 444352.284 | 444352.284–444352.284 | 3916032 | 211467520.0 |
| bufferFullReplacements | 27.787 | 27.787–27.787 | 28 | 8336.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 4.973 | 4.973–4.973 | 5 | 1492.0 |
| draws | 10.907 | 10.907–10.907 | 11 | 3272.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 766.6 | 766.6–766.6 |
