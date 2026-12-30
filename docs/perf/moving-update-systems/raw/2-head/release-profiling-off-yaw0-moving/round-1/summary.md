| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 20.280 | 20.280–20.280 | n/a |
| frame p95 | 27.160 | 27.160–27.160 | n/a |
| frame p99 | 42.110 | 42.110–42.110 | n/a |
| steady frame avg | 18.660 | 18.660–18.660 | n/a |
| steady frame p95 | 27.160 | 27.160–27.160 | n/a |
| steady frame p99 | 28.210 | 28.210–28.210 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 4.747 | 4.747–4.747 | n/a |
| frame split RENDER | 6.393 | 6.393–6.393 | n/a |
| frame split GPU | 11.421 | 11.421–11.421 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -2.277 | -2.277–-2.277 | n/a |
| GPU frame commandBufferSpans | 11.421 | 11.421–11.421 | n/a |
| GPU frame envelope | 11.421 | 11.421–11.421 | n/a |
| input_to_present mean | 22.430 | 22.430–22.430 | n/a |
| input_to_present p99 | 33.792 | 33.792–33.792 | n/a |
| cursor_to_present mean | 18.327 | 18.327–18.327 | n/a |
| cursor_to_present p99 | 20.013 | 20.013–20.013 | n/a |
| frame_start_to_submit mean | 10.997 | 10.997–10.997 | n/a |
| frame_start_to_submit p99 | 17.809 | 17.809–17.809 | n/a |
| submit_to_present mean | 11.874 | 11.874–11.874 | n/a |
| submit_to_present p99 | 12.449 | 12.449–12.449 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 18.665 | 27.164 | 28.208 | 42.106 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.20 | 1.20–1.20 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 4=38 5=35 6=24 7=27 8=23 9=13 10=20 11=18 12=13 13=14 | 0.0005 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 3 | 5.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 41943040 | 62914560.0 |
| bufferStagedPatches | 6.022 | 6.022–6.022 | 9 | 1808.0 |
| bufferStagedBytes | 16016956.640 | 16016956.640–16016956.640 | 36140776 | 4824664692.0 |
| bufferStagedGpuCopies | 8.902 | 8.902–8.902 | 14 | 2499.0 |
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
