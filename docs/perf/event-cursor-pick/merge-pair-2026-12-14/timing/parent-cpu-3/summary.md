| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 13.520 | 13.520–13.520 | n/a |
| frame p95 | 19.110 | 19.110–19.110 | n/a |
| frame p99 | 32.560 | 32.560–32.560 | n/a |
| steady frame avg | 13.140 | 13.140–13.140 | n/a |
| steady frame p95 | 18.900 | 18.900–18.900 | n/a |
| steady frame p99 | 21.450 | 21.450–21.450 | n/a |
| frame split INPUT | 0.002 | 0.002–0.002 | n/a |
| frame split UPDATE | 5.641 | 5.641–5.641 | n/a |
| frame split RENDER | 3.537 | 3.537–3.537 | n/a |
| frame split GPU | 3.100 | 3.100–3.100 | n/a |
| frame split Pacing | 0.391 | 0.391–0.391 | n/a |
| frame split Remainder | 0.852 | 0.852–0.852 | n/a |
| GPU frame commandBufferSpans | 3.100 | 3.100–3.100 | n/a |
| GPU frame envelope | 3.100 | 3.100–3.100 | n/a |
| input_to_present mean | 15.553 | 15.553–15.553 | n/a |
| input_to_present p99 | 22.173 | 22.173–22.173 | n/a |
| cursor_to_present mean | 7.122 | 7.122–7.122 | n/a |
| cursor_to_present p99 | 12.935 | 12.935–12.935 | n/a |
| frame_start_to_submit mean | 8.978 | 8.978–8.978 | n/a |
| frame_start_to_submit p99 | 17.112 | 17.112–17.112 | n/a |
| submit_to_present mean | 3.613 | 3.613–3.613 | n/a |
| submit_to_present p99 | 9.143 | 9.143–9.143 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 13.135 | 18.905 | 21.454 | 26.524 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.80 | 0.80–0.80 | 5 |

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
| sampled at each frame end | 188.2 | 188.2–188.2 |
