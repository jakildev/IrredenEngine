| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 13.220 | 13.220–13.220 | n/a |
| frame p95 | 15.420 | 15.420–15.420 | n/a |
| frame p99 | 33.050 | 33.050–33.050 | n/a |
| steady frame avg | 12.640 | 12.640–12.640 | n/a |
| steady frame p95 | 15.210 | 15.210–15.210 | n/a |
| steady frame p99 | 17.570 | 17.570–17.570 | n/a |
| frame split INPUT | 0.001 | 0.001–0.001 | n/a |
| frame split UPDATE | 5.640 | 5.640–5.640 | n/a |
| frame split RENDER | 3.479 | 3.479–3.479 | n/a |
| frame split GPU | 2.795 | 2.795–2.795 | n/a |
| frame split Pacing | 0.392 | 0.392–0.392 | n/a |
| frame split Remainder | 0.918 | 0.918–0.918 | n/a |
| GPU frame commandBufferSpans | 2.795 | 2.795–2.795 | n/a |
| GPU frame envelope | 2.795 | 2.795–2.795 | n/a |
| input_to_present mean | 15.406 | 15.406–15.406 | n/a |
| input_to_present p99 | 22.081 | 22.081–22.081 | n/a |
| cursor_to_present mean | 6.705 | 6.705–6.705 | n/a |
| cursor_to_present p99 | 10.347 | 10.347–10.347 | n/a |
| frame_start_to_submit mean | 8.835 | 8.835–8.835 | n/a |
| frame_start_to_submit p99 | 11.278 | 11.278–11.278 | n/a |
| submit_to_present mean | 3.264 | 3.264–3.264 | n/a |
| submit_to_present p99 | 6.838 | 6.838–6.838 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 12.641 | 15.210 | 17.574 | 20.331 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.80 | 0.80–0.80 | 6 |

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
