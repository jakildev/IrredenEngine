| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 14.740 | 14.740–14.740 | n/a |
| frame p95 | 18.340 | 18.340–18.340 | n/a |
| frame p99 | 38.480 | 38.480–38.480 | n/a |
| steady frame avg | 14.210 | 14.210–14.210 | n/a |
| steady frame p95 | 18.030 | 18.030–18.030 | n/a |
| steady frame p99 | 21.160 | 21.160–21.160 | n/a |
| frame split INPUT | 0.002 | 0.002–0.002 | n/a |
| frame split UPDATE | 7.123 | 7.123–7.123 | n/a |
| frame split RENDER | 3.489 | 3.489–3.489 | n/a |
| frame split GPU | 2.990 | 2.990–2.990 | n/a |
| frame split Pacing | 0.243 | 0.243–0.243 | n/a |
| frame split Remainder | 0.892 | 0.892–0.892 | n/a |
| GPU frame commandBufferSpans | 2.990 | 2.990–2.990 | n/a |
| GPU frame envelope | 2.990 | 2.990–2.990 | n/a |
| input_to_present mean | 16.035 | 16.035–16.035 | n/a |
| input_to_present p99 | 22.713 | 22.713–22.713 | n/a |
| cursor_to_present mean | 6.938 | 6.938–6.938 | n/a |
| cursor_to_present p99 | 12.170 | 12.170–12.170 | n/a |
| frame_start_to_submit mean | 10.332 | 10.332–10.332 | n/a |
| frame_start_to_submit p99 | 12.377 | 12.377–12.377 | n/a |
| submit_to_present mean | 3.477 | 3.477–3.477 | n/a |
| submit_to_present p99 | 8.568 | 8.568–8.568 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 14.214 | 18.027 | 21.157 | 27.714 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.90 | 0.90–0.90 | 6 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | 0.0003 |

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
