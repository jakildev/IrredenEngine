| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 8.370 | 8.370–8.370 | n/a |
| frame p95 | 8.700 | 8.700–8.700 | n/a |
| frame p99 | 9.300 | 9.300–9.300 | n/a |
| steady frame avg | 8.330 | 8.330–8.330 | n/a |
| steady frame p95 | 8.660 | 8.660–8.660 | n/a |
| steady frame p99 | 9.130 | 9.130–9.130 | n/a |
| frame split INPUT | 0.013 | 0.013–0.013 | n/a |
| frame split UPDATE | 0.260 | 0.260–0.260 | n/a |
| frame split RENDER | 1.128 | 1.128–1.128 | n/a |
| frame split GPU | 4.562 | 4.562–4.562 | n/a |
| frame split Pacing | 6.779 | 6.779–6.779 | n/a |
| frame split Remainder | -4.368 | -4.368–-4.368 | n/a |
| GPU frame commandBufferSpans | 4.562 | 4.562–4.562 | n/a |
| GPU frame envelope | 4.562 | 4.562–4.562 | n/a |
| input_to_present mean | 10.367 | 10.367–10.367 | n/a |
| input_to_present p99 | 15.587 | 15.587–15.587 | n/a |
| cursor_to_present mean | 6.033 | 6.033–6.033 | n/a |
| cursor_to_present p99 | 7.512 | 7.512–7.512 | n/a |
| frame_start_to_submit mean | 1.323 | 1.323–1.323 | n/a |
| frame_start_to_submit p99 | 3.456 | 3.456–3.456 | n/a |
| submit_to_present mean | 5.010 | 5.010–5.010 | n/a |
| submit_to_present p99 | 6.374 | 6.374–6.374 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 8.335 | 8.658 | 9.127 | 9.225 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.50 | 0.50–0.50 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.0002 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 1 | 2.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 4194304 | 8388608.0 |
| bufferStagedPatches | 10.169 | 10.169–10.169 | 15 | 3055.0 |
| bufferStagedBytes | 231574.436 | 231574.436–231574.436 | 2114108 | 68915440.0 |
| bufferFullReplacements | 14.124 | 14.124–14.124 | 21 | 4243.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 187.0 | 187.0–187.0 |
