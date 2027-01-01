| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 17.610 | 17.610–17.610 | n/a |
| frame p95 | 23.570 | 23.570–23.570 | n/a |
| frame p99 | 27.630 | 27.630–27.630 | n/a |
| steady frame avg | 16.170 | 16.170–16.170 | n/a |
| steady frame p95 | 19.760 | 19.760–19.760 | n/a |
| steady frame p99 | 23.780 | 23.780–23.780 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 4.162 | 4.162–4.162 | n/a |
| frame split RENDER | 4.096 | 4.096–4.096 | n/a |
| frame split GPU | 12.150 | 12.150–12.150 | n/a |
| frame split Pacing | 0.003 | 0.003–0.003 | n/a |
| frame split Remainder | -2.801 | -2.801–-2.801 | n/a |
| GPU frame commandBufferSpans | 12.150 | 12.150–12.150 | n/a |
| GPU frame envelope | 12.150 | 12.150–12.150 | n/a |
| input_to_present mean | 21.585 | 21.585–21.585 | n/a |
| input_to_present p99 | 31.493 | 31.493–31.493 | n/a |
| cursor_to_present mean | 16.835 | 16.835–16.835 | n/a |
| cursor_to_present p99 | 23.401 | 23.401–23.401 | n/a |
| frame_start_to_submit mean | 8.060 | 8.060–8.060 | n/a |
| frame_start_to_submit p99 | 12.781 | 12.781–12.781 | n/a |
| submit_to_present mean | 12.767 | 12.767–12.767 | n/a |
| submit_to_present p99 | 18.650 | 18.650–18.650 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 16.175 | 19.763 | 23.779 | 24.912 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.00 | 1.00–1.00 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 4=21 5=24 6=15 7=20 8=18 9=21 10=30 11=22 12=22 13=32 | 0.0013 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 3 | 5.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 41943040 | 62914560.0 |
| bufferStagedPatches | 6.173 | 6.173–6.173 | 9 | 1851.0 |
| bufferStagedBytes | 16119207.876 | 16119207.876–16119207.876 | 36140776 | 4854263560.0 |
| bufferStagedGpuCopies | 9.520 | 9.520–9.520 | 14 | 2621.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 13.258 | 13.258–13.258 | 19 | 3976.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 335.6 | 335.6–335.6 |
