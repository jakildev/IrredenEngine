| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 10.440 | 10.440–10.440 | n/a |
| frame p95 | 11.180 | 11.180–11.180 | n/a |
| frame p99 | 11.430 | 11.430–11.430 | n/a |
| steady frame avg | 10.440 | 10.440–10.440 | n/a |
| steady frame p95 | 11.230 | 11.230–11.230 | n/a |
| steady frame p99 | 11.430 | 11.430–11.430 | n/a |
| frame split INPUT | 0.003 | 0.003–0.003 | n/a |
| frame split UPDATE | 0.034 | 0.034–0.034 | n/a |
| frame split RENDER | 2.581 | 2.581–2.581 | n/a |
| frame split GPU | 8.966 | 8.966–8.966 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -1.148 | -1.148–-1.148 | n/a |
| GPU frame commandBufferSpans | 8.966 | 8.966–8.966 | n/a |
| GPU frame envelope | 8.966 | 8.966–8.966 | n/a |
| input_to_present mean | 15.760 | 15.760–15.760 | n/a |
| input_to_present p99 | 24.404 | 24.404–24.404 | n/a |
| cursor_to_present mean | 11.817 | 11.817–11.817 | n/a |
| cursor_to_present p99 | 13.615 | 13.615–13.615 | n/a |
| frame_start_to_submit mean | 2.686 | 2.686–2.686 | n/a |
| frame_start_to_submit p99 | 3.616 | 3.616–3.616 | n/a |
| submit_to_present mean | 9.222 | 9.222–9.222 | n/a |
| submit_to_present p99 | 10.422 | 10.422–10.422 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 10.436 | 11.228 | 11.430 | 12.315 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.60 | 0.60–0.60 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 58.310 (0.000) | 58515 / 0 (301) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | 0.0002 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 45.729 | 45.729–45.729 | 46 | 13716.0 |
| bufferStagedBytes | 2115697.244 | 2115697.244–2115697.244 | 2129116 | 633290224.0 |
| bufferFullReplacements | 32.178 | 32.178–32.178 | 35 | 9650.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 5.000 | 5.000–5.000 | 5 | 1500.0 |
| draws | 11.000 | 11.000–11.000 | 11 | 3300.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 755.4 | 755.4–755.4 |
