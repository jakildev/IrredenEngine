| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 8.370 | 8.370–8.370 | n/a |
| frame p95 | 8.920 | 8.920–8.920 | n/a |
| frame p99 | 9.220 | 9.220–9.220 | n/a |
| steady frame avg | 8.330 | 8.330–8.330 | n/a |
| steady frame p95 | 8.840 | 8.840–8.840 | n/a |
| steady frame p99 | 9.150 | 9.150–9.150 | n/a |
| frame split INPUT | 0.017 | 0.017–0.017 | n/a |
| frame split UPDATE | 0.356 | 0.356–0.356 | n/a |
| frame split RENDER | 1.554 | 1.554–1.554 | n/a |
| frame split GPU | 3.921 | 3.921–3.921 | n/a |
| frame split Pacing | 6.187 | 6.187–6.187 | n/a |
| frame split Remainder | -3.660 | -3.660–-3.660 | n/a |
| GPU frame commandBufferSpans | 3.921 | 3.921–3.921 | n/a |
| GPU frame envelope | 3.921 | 3.921–3.921 | n/a |
| input_to_present mean | 10.442 | 10.442–10.442 | n/a |
| input_to_present p99 | 15.429 | 15.429–15.429 | n/a |
| cursor_to_present mean | 6.016 | 6.016–6.016 | n/a |
| cursor_to_present p99 | 8.800 | 8.800–8.800 | n/a |
| frame_start_to_submit mean | 2.059 | 2.059–2.059 | n/a |
| frame_start_to_submit p99 | 3.887 | 3.887–3.887 | n/a |
| submit_to_present mean | 4.412 | 4.412–4.412 | n/a |
| submit_to_present p99 | 6.643 | 6.643–6.643 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 8.330 | 8.842 | 9.152 | 9.221 |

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
| bufferStagedPatches | 10.858 | 10.858–10.858 | 15 | 3250.0 |
| bufferStagedBytes | 559272.053 | 559272.053–559272.053 | 2114108 | 163702452.0 |
| bufferFullReplacements | 14.764 | 14.764–14.764 | 21 | 4420.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 187.0 | 187.0–187.0 |
