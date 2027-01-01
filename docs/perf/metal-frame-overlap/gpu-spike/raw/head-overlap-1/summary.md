| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 15.060 | 15.060–15.060 | n/a |
| frame p95 | 16.060 | 16.060–16.060 | n/a |
| frame p99 | 209.330 | 209.330–209.330 | n/a |
| steady frame avg | 16.060 | 16.060–16.060 | n/a |
| steady frame p95 | 16.110 | 16.110–16.110 | n/a |
| steady frame p99 | 209.330 | 209.330–209.330 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.029 | 0.029–0.029 | n/a |
| frame split RENDER | 4.281 | 4.281–4.281 | n/a |
| frame split GPU | 10.681 | 10.681–10.681 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 0.068 | 0.068–0.068 | n/a |
| GPU frame commandBufferSpans | 10.681 | 10.681–10.681 | n/a |
| GPU frame envelope | 10.681 | 10.681–10.681 | n/a |
| input_to_present mean | 23.836 | 23.836–23.836 | n/a |
| input_to_present p99 | 215.241 | 215.241–215.241 | n/a |
| cursor_to_present mean | 21.248 | 21.248–21.248 | n/a |
| cursor_to_present p99 | 215.199 | 215.199–215.199 | n/a |
| frame_start_to_submit mean | 7.513 | 7.513–7.513 | n/a |
| frame_start_to_submit p99 | 200.698 | 200.698–200.698 | n/a |
| submit_to_present mean | 13.808 | 13.808–13.808 | n/a |
| submit_to_present p99 | 209.073 | 209.073–209.073 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 16.057 | 16.113 | 209.331 | 212.977 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.90 | 0.90–0.90 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 8.00% (0-3) | 0=7 1=7 2=4 9=80 10=72 11=17 12=38 | 0.0005 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 5.040 | 5.040–5.040 | 8 | 1509.0 |
| bufferStagedBytes | 43946.613 | 43946.613–43946.613 | 2128572 | 11071188.0 |
| bufferStagedGpuCopies | 5.040 | 5.040–5.040 | 8 | 1509.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 13.080 | 13.080–13.080 | 19 | 3918.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 313.1 | 313.1–313.1 |
