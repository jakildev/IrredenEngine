| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 12.900 | 12.900–12.900 | n/a |
| frame p95 | 18.620 | 18.620–18.620 | n/a |
| frame p99 | 32.940 | 32.940–32.940 | n/a |
| steady frame avg | 11.830 | 11.830–11.830 | n/a |
| steady frame p95 | 15.530 | 15.530–15.530 | n/a |
| steady frame p99 | 18.100 | 18.100–18.100 | n/a |
| frame split INPUT | 0.001 | 0.001–0.001 | n/a |
| frame split UPDATE | 5.502 | 5.502–5.502 | n/a |
| frame split RENDER | 3.533 | 3.533–3.533 | n/a |
| frame split GPU | 3.014 | 3.014–3.014 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 0.851 | 0.851–0.851 | n/a |
| GPU frame commandBufferSpans | 3.014 | 3.014–3.014 | n/a |
| GPU frame envelope | 3.014 | 3.014–3.014 | n/a |
| input_to_present mean | 15.615 | 15.615–15.615 | n/a |
| input_to_present p99 | 21.681 | 21.681–21.681 | n/a |
| cursor_to_present mean | 6.646 | 6.646–6.646 | n/a |
| cursor_to_present p99 | 10.956 | 10.956–10.956 | n/a |
| frame_start_to_submit mean | 8.534 | 8.534–8.534 | n/a |
| frame_start_to_submit p99 | 11.143 | 11.143–11.143 | n/a |
| submit_to_present mean | 3.154 | 3.154–3.154 | n/a |
| submit_to_present p99 | 7.374 | 7.374–7.374 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 11.827 | 15.533 | 18.102 | 19.389 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.80 | 0.80–0.80 | 6 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | 0.0004 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 1 | 1.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 4194304 | 4194304.0 |
| bufferStagedPatches | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| bufferStagedBytes | 148.000 | 148.000–148.000 | 148 | 44400.0 |
| bufferFullReplacements | 15.000 | 15.000–15.000 | 18 | 4503.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 213.9 | 213.9–213.9 |
