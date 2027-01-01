| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 12.520 | 12.520–12.520 | n/a |
| frame p95 | 14.000 | 14.000–14.000 | n/a |
| frame p99 | 15.910 | 15.910–15.910 | n/a |
| steady frame avg | 12.550 | 12.550–12.550 | n/a |
| steady frame p95 | 13.910 | 13.910–13.910 | n/a |
| steady frame p99 | 15.430 | 15.430–15.430 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.020 | 0.020–0.020 | n/a |
| frame split RENDER | 3.482 | 3.482–3.482 | n/a |
| frame split GPU | 10.662 | 10.662–10.662 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -1.647 | -1.647–-1.647 | n/a |
| GPU frame commandBufferSpans | 10.662 | 10.662–10.662 | n/a |
| GPU frame envelope | 10.662 | 10.662–10.662 | n/a |
| input_to_present mean | 17.523 | 17.523–17.523 | n/a |
| input_to_present p99 | 30.302 | 30.302–30.302 | n/a |
| cursor_to_present mean | 14.482 | 14.482–14.482 | n/a |
| cursor_to_present p99 | 18.088 | 18.088–18.088 | n/a |
| frame_start_to_submit mean | 3.560 | 3.560–3.560 | n/a |
| frame_start_to_submit p99 | 6.819 | 6.819–6.819 | n/a |
| submit_to_present mean | 10.968 | 10.968–10.968 | n/a |
| submit_to_present p99 | 11.766 | 11.766–11.766 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 12.554 | 13.912 | 15.425 | 15.912 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.80 | 0.80–0.80 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 9=71 10=19 11=131 12=4 | 0.0002 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 5.116 | 5.116–5.116 | 8 | 1539.0 |
| bufferStagedBytes | 109400.213 | 109400.213–109400.213 | 2128572 | 36330972.0 |
| bufferStagedGpuCopies | 5.116 | 5.116–5.116 | 8 | 1539.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 13.129 | 13.129–13.129 | 19 | 3945.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 313.1 | 313.1–313.1 |
