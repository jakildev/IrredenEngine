| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 13.350 | 13.350–13.350 | n/a |
| frame p95 | 15.200 | 15.200–15.200 | n/a |
| frame p99 | 28.600 | 28.600–28.600 | n/a |
| steady frame avg | 12.950 | 12.950–12.950 | n/a |
| steady frame p95 | 15.010 | 15.010–15.010 | n/a |
| steady frame p99 | 17.820 | 17.820–17.820 | n/a |
| frame split INPUT | 0.001 | 0.001–0.001 | n/a |
| frame split UPDATE | 5.867 | 5.867–5.867 | n/a |
| frame split RENDER | 3.519 | 3.519–3.519 | n/a |
| frame split GPU | 2.686 | 2.686–2.686 | n/a |
| frame split Pacing | 0.376 | 0.376–0.376 | n/a |
| frame split Remainder | 0.900 | 0.900–0.900 | n/a |
| GPU frame commandBufferSpans | 2.686 | 2.686–2.686 | n/a |
| GPU frame envelope | 2.686 | 2.686–2.686 | n/a |
| input_to_present mean | 15.571 | 15.571–15.571 | n/a |
| input_to_present p99 | 22.242 | 22.242–22.242 | n/a |
| cursor_to_present mean | 6.695 | 6.695–6.695 | n/a |
| cursor_to_present p99 | 10.335 | 10.335–10.335 | n/a |
| frame_start_to_submit mean | 9.215 | 9.215–9.215 | n/a |
| frame_start_to_submit p99 | 11.286 | 11.286–11.286 | n/a |
| submit_to_present mean | 3.206 | 3.206–3.206 | n/a |
| submit_to_present p99 | 6.813 | 6.813–6.813 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 12.953 | 15.007 | 17.824 | 19.846 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.80 | 0.80–0.80 | 5 |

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
| sampled at each frame end | 187.8 | 187.8–187.8 |
