| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 13.080 | 13.080–13.080 | n/a |
| frame p95 | 16.150 | 16.150–16.150 | n/a |
| frame p99 | 27.460 | 27.460–27.460 | n/a |
| steady frame avg | 12.740 | 12.740–12.740 | n/a |
| steady frame p95 | 16.120 | 16.120–16.120 | n/a |
| steady frame p99 | 18.860 | 18.860–18.860 | n/a |
| frame split INPUT | 0.001 | 0.001–0.001 | n/a |
| frame split UPDATE | 5.441 | 5.441–5.441 | n/a |
| frame split RENDER | 3.474 | 3.474–3.474 | n/a |
| frame split GPU | 2.906 | 2.906–2.906 | n/a |
| frame split Pacing | 0.406 | 0.406–0.406 | n/a |
| frame split Remainder | 0.848 | 0.848–0.848 | n/a |
| GPU frame commandBufferSpans | 2.906 | 2.906–2.906 | n/a |
| GPU frame envelope | 2.906 | 2.906–2.906 | n/a |
| input_to_present mean | 15.404 | 15.404–15.404 | n/a |
| input_to_present p99 | 22.358 | 22.358–22.358 | n/a |
| cursor_to_present mean | 6.863 | 6.863–6.863 | n/a |
| cursor_to_present p99 | 11.603 | 11.603–11.603 | n/a |
| frame_start_to_submit mean | 8.778 | 8.778–8.778 | n/a |
| frame_start_to_submit p99 | 11.021 | 11.021–11.021 | n/a |
| submit_to_present mean | 3.411 | 3.411–3.411 | n/a |
| submit_to_present p99 | 8.004 | 8.004–8.004 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 12.743 | 16.117 | 18.865 | 19.121 |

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
| sampled at each frame end | 188.2 | 188.2–188.2 |
