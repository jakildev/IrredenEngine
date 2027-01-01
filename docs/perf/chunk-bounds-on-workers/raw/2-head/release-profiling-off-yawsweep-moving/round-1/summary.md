| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 15.030 | 15.030–15.030 | n/a |
| frame p95 | 19.470 | 19.470–19.470 | n/a |
| frame p99 | 32.070 | 32.070–32.070 | n/a |
| steady frame avg | 13.380 | 13.380–13.380 | n/a |
| steady frame p95 | 18.520 | 18.520–18.520 | n/a |
| steady frame p99 | 24.860 | 24.860–24.860 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 3.739 | 3.739–3.739 | n/a |
| frame split RENDER | 4.623 | 4.623–4.623 | n/a |
| frame split GPU | 8.634 | 8.634–8.634 | n/a |
| frame split Pacing | 0.002 | 0.002–0.002 | n/a |
| frame split Remainder | -1.973 | -1.973–-1.973 | n/a |
| GPU frame commandBufferSpans | 8.634 | 8.634–8.634 | n/a |
| GPU frame envelope | 8.634 | 8.634–8.634 | n/a |
| input_to_present mean | 20.067 | 20.067–20.067 | n/a |
| input_to_present p99 | 29.733 | 29.733–29.733 | n/a |
| cursor_to_present mean | 13.699 | 13.699–13.699 | n/a |
| cursor_to_present p99 | 15.513 | 15.513–15.513 | n/a |
| frame_start_to_submit mean | 8.139 | 8.139–8.139 | n/a |
| frame_start_to_submit p99 | 16.209 | 16.209–16.209 | n/a |
| submit_to_present mean | 9.137 | 9.137–9.137 | n/a |
| submit_to_present p99 | 11.503 | 11.503–11.503 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 13.384 | 18.521 | 24.864 | 25.968 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.90 | 0.90–0.90 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (358.800) | 88871 / 0 (295) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 4=17 5=14 6=14 7=11 8=18 9=33 10=31 11=16 12=41 13=30 | 0.0003 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 3 | 6.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 41943040 | 67108864.0 |
| bufferStagedPatches | 44.120 | 44.120–44.120 | 47 | 13210.0 |
| bufferStagedBytes | 16382945.867 | 16382945.867–16382945.867 | 36140776 | 4898024596.0 |
| bufferStagedGpuCopies | 45.316 | 45.316–45.316 | 61 | 13746.0 |
| bufferStagedIndexBytes | 444352.284 | 444352.284–444352.284 | 3916032 | 211468544.0 |
| bufferFullReplacements | 28.836 | 28.836–28.836 | 35 | 8599.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 4.973 | 4.973–4.973 | 5 | 1492.0 |
| draws | 10.907 | 10.907–10.907 | 11 | 3272.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 766.6 | 766.6–766.6 |
