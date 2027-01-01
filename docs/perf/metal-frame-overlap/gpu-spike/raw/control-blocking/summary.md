| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 15.600 | 15.600–15.600 | n/a |
| frame p95 | 14.340 | 14.340–14.340 | n/a |
| frame p99 | 214.670 | 214.670–214.670 | n/a |
| steady frame avg | 16.370 | 16.370–16.370 | n/a |
| steady frame p95 | 15.650 | 15.650–15.650 | n/a |
| steady frame p99 | 214.670 | 214.670–214.670 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.021 | 0.021–0.021 | n/a |
| frame split RENDER | 2.187 | 2.187–2.187 | n/a |
| frame split GPU | 10.707 | 10.707–10.707 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 2.687 | 2.687–2.687 | n/a |
| GPU frame commandBufferSpans | 10.707 | 10.707–10.707 | n/a |
| GPU frame envelope | 10.707 | 10.707–10.707 | n/a |
| input_to_present mean | 18.733 | 18.733–18.733 | n/a |
| input_to_present p99 | 214.427 | 214.427–214.427 | n/a |
| cursor_to_present mean | 16.164 | 16.164–16.164 | n/a |
| cursor_to_present p99 | 214.399 | 214.399–214.399 | n/a |
| frame_start_to_submit mean | 2.373 | 2.373–2.373 | n/a |
| frame_start_to_submit p99 | 11.520 | 11.520–11.520 | n/a |
| submit_to_present mean | 13.851 | 13.851–13.851 | n/a |
| submit_to_present p99 | 212.438 | 212.438–212.438 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 16.365 | 15.650 | 214.674 | 216.612 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.90 | 0.90–0.90 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | 2.67% (0-3) | 0=4 1=1 2=1 5=6 6=6 7=7 8=8 9=55 10=57 11=51 12=18 13=11 | 0.0007 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 5.000 | 5.000–5.000 | 5 | 1500.0 |
| bufferStagedBytes | 15776.000 | 15776.000–15776.000 | 15776 | 4732800.0 |
| bufferStagedGpuCopies | 5.000 | 5.000–5.000 | 5 | 1500.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 13.000 | 13.000–13.000 | 13 | 3900.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 313.1 | 313.1–313.1 |
