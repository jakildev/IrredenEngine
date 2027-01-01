| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 12.100 | 12.100–12.100 | n/a |
| frame p95 | 12.510 | 12.510–12.510 | n/a |
| frame p99 | 12.660 | 12.660–12.660 | n/a |
| steady frame avg | 12.090 | 12.090–12.090 | n/a |
| steady frame p95 | 12.270 | 12.270–12.270 | n/a |
| steady frame p99 | 12.390 | 12.390–12.390 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.017 | 0.017–0.017 | n/a |
| frame split RENDER | 2.154 | 2.154–2.154 | n/a |
| frame split GPU | 11.076 | 11.076–11.076 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -1.147 | -1.147–-1.147 | n/a |
| GPU frame commandBufferSpans | 11.076 | 11.076–11.076 | n/a |
| GPU frame envelope | 11.076 | 11.076–11.076 | n/a |
| input_to_present mean | 16.537 | 16.537–16.537 | n/a |
| input_to_present p99 | 25.618 | 25.618–25.618 | n/a |
| cursor_to_present mean | 13.188 | 13.188–13.188 | n/a |
| cursor_to_present p99 | 13.607 | 13.607–13.607 | n/a |
| frame_start_to_submit mean | 2.084 | 2.084–2.084 | n/a |
| frame_start_to_submit p99 | 2.471 | 2.471–2.471 | n/a |
| submit_to_present mean | 11.153 | 11.153–11.153 | n/a |
| submit_to_present p99 | 11.479 | 11.479–11.479 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 12.085 | 12.272 | 12.390 | 12.578 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.70 | 0.70–0.70 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 4=32 5=48 6=26 7=15 8=50 9=35 10=8 11=3 12=3 13=5 | 0.0001 |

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
