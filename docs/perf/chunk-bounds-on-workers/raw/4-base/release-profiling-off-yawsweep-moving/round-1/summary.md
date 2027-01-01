| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 21.550 | 21.550–21.550 | n/a |
| frame p95 | 24.650 | 24.650–24.650 | n/a |
| frame p99 | 32.900 | 32.900–32.900 | n/a |
| steady frame avg | 20.820 | 20.820–20.820 | n/a |
| steady frame p95 | 24.650 | 24.650–24.650 | n/a |
| steady frame p99 | 25.360 | 25.360–25.360 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 4.638 | 4.638–4.638 | n/a |
| frame split RENDER | 6.454 | 6.454–6.454 | n/a |
| frame split GPU | 9.004 | 9.004–9.004 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 1.449 | 1.449–1.449 | n/a |
| GPU frame commandBufferSpans | 9.003 | 9.003–9.003 | n/a |
| GPU frame envelope | 9.003 | 9.003–9.003 | n/a |
| input_to_present mean | 19.711 | 19.711–19.711 | n/a |
| input_to_present p99 | 22.012 | 22.012–22.012 | n/a |
| cursor_to_present mean | 16.053 | 16.053–16.053 | n/a |
| cursor_to_present p99 | 18.419 | 18.419–18.419 | n/a |
| frame_start_to_submit mean | 10.927 | 10.927–10.927 | n/a |
| frame_start_to_submit p99 | 14.018 | 14.018–14.018 | n/a |
| submit_to_present mean | 9.729 | 9.729–9.729 | n/a |
| submit_to_present p99 | 12.201 | 12.201–12.201 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 20.821 | 24.650 | 25.362 | 25.904 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.30 | 1.30–1.30 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (358.800) | 97527 / 0 (295) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | 0.00% (0-3) | 4=29 5=35 6=47 7=41 8=27 9=10 10=8 11=5 12=13 13=10 | 0.0003 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 3 | 6.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 41943040 | 67108864.0 |
| bufferStagedPatches | 43.493 | 43.493–43.493 | 44 | 13051.0 |
| bufferStagedBytes | 15923424.569 | 15923424.569–15923424.569 | 36140776 | 4781947336.0 |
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
