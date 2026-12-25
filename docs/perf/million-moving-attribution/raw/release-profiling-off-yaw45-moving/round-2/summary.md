| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 21.710 | 21.710–21.710 | n/a |
| frame p95 | 28.170 | 28.170–28.170 | n/a |
| frame p99 | 41.360 | 41.360–41.360 | n/a |
| steady frame avg | 19.960 | 19.960–19.960 | n/a |
| steady frame p95 | 25.780 | 25.780–25.780 | n/a |
| steady frame p99 | 28.590 | 28.590–28.590 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 7.295 | 7.295–7.295 | n/a |
| frame split RENDER | 5.087 | 5.087–5.087 | n/a |
| frame split GPU | 7.633 | 7.633–7.633 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 1.696 | 1.696–1.696 | n/a |
| GPU frame commandBufferSpans | 7.633 | 7.633–7.633 | n/a |
| GPU frame envelope | 7.633 | 7.633–7.633 | n/a |
| input_to_present mean | 18.613 | 18.613–18.613 | n/a |
| input_to_present p99 | 21.219 | 21.219–21.219 | n/a |
| cursor_to_present mean | 12.992 | 12.992–12.992 | n/a |
| cursor_to_present p99 | 14.543 | 14.543–14.543 | n/a |
| frame_start_to_submit mean | 11.679 | 11.679–11.679 | n/a |
| frame_start_to_submit p99 | 19.924 | 19.924–19.924 | n/a |
| submit_to_present mean | 8.150 | 8.150–8.150 | n/a |
| submit_to_present p99 | 9.596 | 9.596–9.596 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 19.959 | 25.778 | 28.591 | 37.938 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.20 | 1.20–1.20 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 45.000 (0.000) | 52207 / 0 (299) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | 0.00% (0-3) | 4=37 5=52 6=61 7=45 8=27 10=1 12=2 | 0.0006 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 3 | 5.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 41943040 | 62914560.0 |
| bufferStagedPatches | 44.000 | 44.000–44.000 | 47 | 13203.0 |
| bufferStagedBytes | 15070144.000 | 15070144.000–15070144.000 | 36141320 | 4542114376.0 |
| bufferStagedGpuCopies | 44.000 | 44.000–44.000 | 47 | 13203.0 |
| bufferStagedIndexBytes | 3763456.000 | 3763456.000–3763456.000 | 3763456 | 1125273344.0 |
| bufferFullReplacements | 28.000 | 28.000–28.000 | 28 | 8399.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 5.000 | 5.000–5.000 | 5 | 1500.0 |
| draws | 11.000 | 11.000–11.000 | 11 | 3300.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 757.2 | 757.2–757.2 |
