| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 13.240 | 13.240–13.240 | n/a |
| frame p95 | 18.800 | 18.800–18.800 | n/a |
| frame p99 | 32.000 | 32.000–32.000 | n/a |
| steady frame avg | 12.610 | 12.610–12.610 | n/a |
| steady frame p95 | 18.680 | 18.680–18.680 | n/a |
| steady frame p99 | 19.950 | 19.950–19.950 | n/a |
| frame split INPUT | 0.001 | 0.001–0.001 | n/a |
| frame split UPDATE | 5.623 | 5.623–5.623 | n/a |
| frame split RENDER | 3.545 | 3.545–3.545 | n/a |
| frame split GPU | 3.234 | 3.234–3.234 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 0.833 | 0.833–0.833 | n/a |
| GPU frame commandBufferSpans | 3.234 | 3.234–3.234 | n/a |
| GPU frame envelope | 3.234 | 3.234–3.234 | n/a |
| input_to_present mean | 15.837 | 15.837–15.837 | n/a |
| input_to_present p99 | 21.673 | 21.673–21.673 | n/a |
| cursor_to_present mean | 7.136 | 7.136–7.136 | n/a |
| cursor_to_present p99 | 12.360 | 12.360–12.360 | n/a |
| frame_start_to_submit mean | 8.914 | 8.914–8.914 | n/a |
| frame_start_to_submit p99 | 11.325 | 11.325–11.325 | n/a |
| submit_to_present mean | 3.582 | 3.582–3.582 | n/a |
| submit_to_present p99 | 8.632 | 8.632–8.632 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 12.614 | 18.679 | 19.953 | 25.952 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.80 | 0.80–0.80 | 6 |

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
| sampled at each frame end | 213.9 | 213.9–213.9 |
