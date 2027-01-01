| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 16.510 | 16.510–16.510 | n/a |
| frame p95 | 18.330 | 18.330–18.330 | n/a |
| frame p99 | 18.960 | 18.960–18.960 | n/a |
| steady frame avg | 17.220 | 17.220–17.220 | n/a |
| steady frame p95 | 18.510 | 18.510–18.510 | n/a |
| steady frame p99 | 18.960 | 18.960–18.960 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.020 | 0.020–0.020 | n/a |
| frame split RENDER | 2.072 | 2.072–2.072 | n/a |
| frame split GPU | 15.635 | 15.635–15.635 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -1.221 | -1.221–-1.221 | n/a |
| GPU frame commandBufferSpans | 15.635 | 15.635–15.635 | n/a |
| GPU frame envelope | 15.635 | 15.635–15.635 | n/a |
| input_to_present mean | 18.503 | 18.503–18.503 | n/a |
| input_to_present p99 | 20.984 | 20.984–20.984 | n/a |
| cursor_to_present mean | 18.403 | 18.403–18.403 | n/a |
| cursor_to_present p99 | 20.833 | 20.833–20.833 | n/a |
| frame_start_to_submit mean | 2.169 | 2.169–2.169 | n/a |
| frame_start_to_submit p99 | 3.725 | 3.725–3.725 | n/a |
| submit_to_present mean | 16.294 | 16.294–16.294 | n/a |
| submit_to_present p99 | 17.561 | 17.561–17.561 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 17.218 | 18.512 | 18.964 | 19.021 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.00 | 1.00–1.00 | 2 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 4=20 5=76 6=18 7=1 8=3 9=24 10=76 11=1 12=1 13=5 | 0.0004 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 5.062 | 5.062–5.062 | 8 | 1580.0 |
| bufferStagedBytes | 71839.396 | 71839.396–71839.396 | 2128572 | 70026312.0 |
| bufferStagedGpuCopies | 5.062 | 5.062–5.062 | 8 | 1580.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 13.053 | 13.053–13.053 | 19 | 3992.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 319.6 | 319.6–319.6 |
