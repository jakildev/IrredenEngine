| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 12.690 | 12.690–12.690 | n/a |
| frame p95 | 12.940 | 12.940–12.940 | n/a |
| frame p99 | 12.990 | 12.990–12.990 | n/a |
| steady frame avg | 12.710 | 12.710–12.710 | n/a |
| steady frame p95 | 12.930 | 12.930–12.930 | n/a |
| steady frame p99 | 12.980 | 12.980–12.980 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.017 | 0.017–0.017 | n/a |
| frame split RENDER | 3.062 | 3.062–3.062 | n/a |
| frame split GPU | 11.127 | 11.127–11.127 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -1.517 | -1.517–-1.517 | n/a |
| GPU frame commandBufferSpans | 11.127 | 11.127–11.127 | n/a |
| GPU frame envelope | 11.127 | 11.127–11.127 | n/a |
| input_to_present mean | 17.389 | 17.389–17.389 | n/a |
| input_to_present p99 | 27.653 | 27.653–27.653 | n/a |
| cursor_to_present mean | 14.377 | 14.377–14.377 | n/a |
| cursor_to_present p99 | 15.166 | 15.166–15.166 | n/a |
| frame_start_to_submit mean | 3.090 | 3.090–3.090 | n/a |
| frame_start_to_submit p99 | 3.321 | 3.321–3.321 | n/a |
| submit_to_present mean | 11.323 | 11.323–11.323 | n/a |
| submit_to_present p99 | 12.073 | 12.073–12.073 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 12.711 | 12.928 | 12.979 | 13.150 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.80 | 0.80–0.80 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 9=92 10=133 | 0.0001 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 5.000 | 5.000–5.000 | 7 | 1502.0 |
| bufferStagedBytes | 15776.000 | 15776.000–15776.000 | 2112944 | 6829968.0 |
| bufferStagedGpuCopies | 5.000 | 5.000–5.000 | 7 | 1502.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 13.000 | 13.000–13.000 | 13 | 3900.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 319.6 | 319.6–319.6 |
