| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 24.360 | 24.360–24.360 | n/a |
| frame p95 | 31.740 | 31.740–31.740 | n/a |
| frame p99 | 36.130 | 36.130–36.130 | n/a |
| steady frame avg | 24.330 | 24.330–24.330 | n/a |
| steady frame p95 | 31.740 | 31.740–31.740 | n/a |
| steady frame p99 | 32.300 | 32.300–32.300 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 5.885 | 5.885–5.885 | n/a |
| frame split RENDER | 7.757 | 7.757–7.757 | n/a |
| frame split GPU | 9.245 | 9.245–9.245 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 1.470 | 1.470–1.470 | n/a |
| GPU frame commandBufferSpans | 9.245 | 9.245–9.245 | n/a |
| GPU frame envelope | 9.245 | 9.245–9.245 | n/a |
| input_to_present mean | 22.147 | 22.147–22.147 | n/a |
| input_to_present p99 | 27.244 | 27.244–27.244 | n/a |
| cursor_to_present mean | 18.056 | 18.056–18.056 | n/a |
| cursor_to_present p99 | 22.637 | 22.637–22.637 | n/a |
| frame_start_to_submit mean | 14.116 | 14.116–14.116 | n/a |
| frame_start_to_submit p99 | 20.275 | 20.275–20.275 | n/a |
| submit_to_present mean | 10.041 | 10.041–10.041 | n/a |
| submit_to_present p99 | 12.598 | 12.598–12.598 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 24.328 | 31.741 | 32.303 | 36.129 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.40 | 1.40–1.40 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (358.800) | 97526 / 0 (295) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | 0.00% (0-3) | 4=13 5=7 6=15 7=10 8=14 9=58 10=35 11=18 12=31 13=24 | 0.0004 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 3 | 6.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 41943040 | 67108864.0 |
| bufferStagedPatches | 43.493 | 43.493–43.493 | 44 | 13051.0 |
| bufferStagedBytes | 15923406.364 | 15923406.364–15923406.364 | 36140776 | 4781947336.0 |
| bufferStagedGpuCopies | 44.671 | 44.671–44.671 | 59 | 13583.0 |
| bufferStagedIndexBytes | 444347.733 | 444347.733–444347.733 | 3916032 | 211467520.0 |
| bufferFullReplacements | 27.787 | 27.787–27.787 | 28 | 8336.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 4.973 | 4.973–4.973 | 5 | 1492.0 |
| draws | 10.907 | 10.907–10.907 | 11 | 3272.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 766.6 | 766.6–766.6 |
