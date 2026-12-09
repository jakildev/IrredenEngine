| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 14.790 | 14.790–14.790 | n/a |
| frame p95 | 17.440 | 17.440–17.440 | n/a |
| frame p99 | 43.740 | 43.740–43.740 | n/a |
| steady frame avg | 13.840 | 13.840–13.840 | n/a |
| steady frame p95 | 15.730 | 15.730–15.730 | n/a |
| steady frame p99 | 17.300 | 17.300–17.300 | n/a |
| frame split INPUT | 0.002 | 0.002–0.002 | n/a |
| frame split UPDATE | 7.180 | 7.180–7.180 | n/a |
| frame split RENDER | 3.509 | 3.509–3.509 | n/a |
| frame split GPU | 2.941 | 2.941–2.941 | n/a |
| frame split Pacing | 0.263 | 0.263–0.263 | n/a |
| frame split Remainder | 0.899 | 0.899–0.899 | n/a |
| GPU frame commandBufferSpans | 2.941 | 2.941–2.941 | n/a |
| GPU frame envelope | 2.941 | 2.941–2.941 | n/a |
| input_to_present mean | 15.849 | 15.849–15.849 | n/a |
| input_to_present p99 | 22.433 | 22.433–22.433 | n/a |
| cursor_to_present mean | 6.671 | 6.671–6.671 | n/a |
| cursor_to_present p99 | 8.726 | 8.726–8.726 | n/a |
| frame_start_to_submit mean | 10.180 | 10.180–10.180 | n/a |
| frame_start_to_submit p99 | 12.335 | 12.335–12.335 | n/a |
| submit_to_present mean | 3.206 | 3.206–3.206 | n/a |
| submit_to_present p99 | 5.178 | 5.178–5.178 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 13.841 | 15.731 | 17.296 | 17.445 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.90 | 0.90–0.90 | 6 |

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
