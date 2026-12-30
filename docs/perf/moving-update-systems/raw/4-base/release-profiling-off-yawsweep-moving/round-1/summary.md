| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 17.010 | 17.010–17.010 | n/a |
| frame p95 | 21.990 | 21.990–21.990 | n/a |
| frame p99 | 35.570 | 35.570–35.570 | n/a |
| steady frame avg | 14.860 | 14.860–14.860 | n/a |
| steady frame p95 | 19.630 | 19.630–19.630 | n/a |
| steady frame p99 | 23.800 | 23.800–23.800 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 4.632 | 4.632–4.632 | n/a |
| frame split RENDER | 4.819 | 4.819–4.819 | n/a |
| frame split GPU | 8.866 | 8.866–8.866 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -1.312 | -1.312–-1.312 | n/a |
| GPU frame commandBufferSpans | 8.866 | 8.866–8.866 | n/a |
| GPU frame envelope | 8.866 | 8.866–8.866 | n/a |
| input_to_present mean | 20.142 | 20.142–20.142 | n/a |
| input_to_present p99 | 29.833 | 29.833–29.833 | n/a |
| cursor_to_present mean | 14.106 | 14.106–14.106 | n/a |
| cursor_to_present p99 | 17.608 | 17.608–17.608 | n/a |
| frame_start_to_submit mean | 8.929 | 8.929–8.929 | n/a |
| frame_start_to_submit p99 | 13.501 | 13.501–13.501 | n/a |
| submit_to_present mean | 9.436 | 9.436–9.436 | n/a |
| submit_to_present p99 | 11.900 | 11.900–11.900 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 14.864 | 19.627 | 23.804 | 24.550 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.00 | 1.00–1.00 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (358.800) | 98467 / 0 (295) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 4=21 5=26 6=22 7=26 8=14 9=19 10=27 11=25 12=25 13=20 | 0.0006 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 3 | 6.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 41943040 | 67108864.0 |
| bufferStagedPatches | 43.880 | 43.880–43.880 | 47 | 13138.0 |
| bufferStagedBytes | 16204758.489 | 16204758.489–16204758.489 | 36140776 | 4845251564.0 |
| bufferStagedGpuCopies | 45.062 | 45.062–45.062 | 60 | 13671.0 |
| bufferStagedIndexBytes | 444343.182 | 444343.182–444343.182 | 3916032 | 211466496.0 |
| bufferFullReplacements | 28.467 | 28.467–28.467 | 35 | 8489.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 4.973 | 4.973–4.973 | 5 | 1492.0 |
| draws | 10.907 | 10.907–10.907 | 11 | 3272.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 766.6 | 766.6–766.6 |
