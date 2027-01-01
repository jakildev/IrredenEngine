| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 15.010 | 15.010–15.010 | n/a |
| frame p95 | 16.550 | 16.550–16.550 | n/a |
| frame p99 | 211.310 | 211.310–211.310 | n/a |
| steady frame avg | 15.620 | 15.620–15.620 | n/a |
| steady frame p95 | 16.770 | 16.770–16.770 | n/a |
| steady frame p99 | 211.310 | 211.310–211.310 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.028 | 0.028–0.028 | n/a |
| frame split RENDER | 4.234 | 4.234–4.234 | n/a |
| frame split GPU | 10.685 | 10.685–10.685 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 0.059 | 0.059–0.059 | n/a |
| GPU frame commandBufferSpans | 10.685 | 10.685–10.685 | n/a |
| GPU frame envelope | 10.685 | 10.685–10.685 | n/a |
| input_to_present mean | 23.318 | 23.318–23.318 | n/a |
| input_to_present p99 | 216.081 | 216.081–216.081 | n/a |
| cursor_to_present mean | 20.517 | 20.517–20.517 | n/a |
| cursor_to_present p99 | 216.050 | 216.050–216.050 | n/a |
| frame_start_to_submit mean | 6.882 | 6.882–6.882 | n/a |
| frame_start_to_submit p99 | 202.815 | 202.815–202.815 | n/a |
| submit_to_present mean | 13.702 | 13.702–13.702 | n/a |
| submit_to_present p99 | 211.131 | 211.131–211.131 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 15.622 | 16.774 | 211.311 | 213.691 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.90 | 0.90–0.90 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 5.33% (0-3) | 0=4 1=3 2=3 3=2 9=60 10=112 11=7 12=34 | 0.0005 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 5.084 | 5.084–5.084 | 8 | 1519.0 |
| bufferStagedBytes | 81368.516 | 81368.516–81368.516 | 2128572 | 19491116.0 |
| bufferStagedGpuCopies | 5.084 | 5.084–5.084 | 8 | 1519.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 13.116 | 13.116–13.116 | 19 | 3926.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 313.1 | 313.1–313.1 |
