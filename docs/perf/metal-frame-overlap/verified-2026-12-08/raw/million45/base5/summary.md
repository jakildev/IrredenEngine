| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 9.970 | 9.970–9.970 | n/a |
| frame p95 | 10.760 | 10.760–10.760 | n/a |
| frame p99 | 11.760 | 11.760–11.760 | n/a |
| steady frame avg | 9.990 | 9.990–9.990 | n/a |
| steady frame p95 | 10.760 | 10.760–10.760 | n/a |
| steady frame p99 | 11.520 | 11.520–11.520 | n/a |
| frame split INPUT | 0.001 | 0.001–0.001 | n/a |
| frame split UPDATE | 0.011 | 0.011–0.011 | n/a |
| frame split RENDER | 0.654 | 0.654–0.654 | n/a |
| frame split GPU | 9.069 | 9.069–9.069 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 0.236 | 0.236–0.236 | n/a |
| GPU frame commandBufferSpans | 9.069 | 9.069–9.069 | n/a |
| GPU frame envelope | 9.069 | 9.069–9.069 | n/a |
| input_to_present mean | 13.838 | 13.838–13.838 | n/a |
| input_to_present p99 | 21.118 | 21.118–21.118 | n/a |
| cursor_to_present mean | 9.812 | 9.812–9.812 | n/a |
| cursor_to_present p99 | 11.344 | 11.344–11.344 | n/a |
| frame_start_to_submit mean | 0.679 | 0.679–0.679 | n/a |
| frame_start_to_submit p99 | 0.764 | 0.764–0.764 | n/a |
| submit_to_present mean | 9.153 | 9.153–9.153 | n/a |
| submit_to_present p99 | 10.692 | 10.692–10.692 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 9.988 | 10.763 | 11.524 | 11.778 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.60 | 0.60–0.60 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 58.310 (0.000) | 58515 / 0 (300) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 224 / 225 | 0 | 0.0003 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 43.000 | 43.000–43.000 | 43 | 12900.0 |
| bufferStagedBytes | 16320.000 | 16320.000–16320.000 | 16320 | 4896000.0 |
| bufferFullReplacements | 28.000 | 28.000–28.000 | 28 | 8400.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 5.000 | 5.000–5.000 | 5 | 1500.0 |
| draws | 11.000 | 11.000–11.000 | 11 | 3300.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 755.7 | 755.7–755.7 |
