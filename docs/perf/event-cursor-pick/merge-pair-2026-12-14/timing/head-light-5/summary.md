| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 8.400 | 8.400–8.400 | n/a |
| frame p95 | 8.810 | 8.810–8.810 | n/a |
| frame p99 | 9.110 | 9.110–9.110 | n/a |
| steady frame avg | 8.330 | 8.330–8.330 | n/a |
| steady frame p95 | 8.790 | 8.790–8.790 | n/a |
| steady frame p99 | 9.100 | 9.100–9.100 | n/a |
| frame split INPUT | 0.017 | 0.017–0.017 | n/a |
| frame split UPDATE | 0.374 | 0.374–0.374 | n/a |
| frame split RENDER | 1.548 | 1.548–1.548 | n/a |
| frame split GPU | 4.858 | 4.858–4.858 | n/a |
| frame split Pacing | 6.012 | 6.012–6.012 | n/a |
| frame split Remainder | -4.408 | -4.408–-4.408 | n/a |
| GPU frame commandBufferSpans | 4.858 | 4.858–4.858 | n/a |
| GPU frame envelope | 4.858 | 4.858–4.858 | n/a |
| input_to_present mean | 11.532 | 11.532–11.532 | n/a |
| input_to_present p99 | 16.085 | 16.085–16.085 | n/a |
| cursor_to_present mean | 7.071 | 7.071–7.071 | n/a |
| cursor_to_present p99 | 8.958 | 8.958–8.958 | n/a |
| frame_start_to_submit mean | 2.132 | 2.132–2.132 | n/a |
| frame_start_to_submit p99 | 3.593 | 3.593–3.593 | n/a |
| submit_to_present mean | 5.432 | 5.432–5.432 | n/a |
| submit_to_present p99 | 6.734 | 6.734–6.734 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 8.331 | 8.786 | 9.099 | 9.109 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.50 | 0.50–0.50 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.0004 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 1 | 2.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 4194304 | 8388608.0 |
| bufferStagedPatches | 11.653 | 11.653–11.653 | 17 | 3458.0 |
| bufferStagedBytes | 867963.164 | 867963.164–867963.164 | 2333068 | 237671036.0 |
| bufferFullReplacements | 15.627 | 15.627–15.627 | 21 | 4644.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 187.0 | 187.0–187.0 |
