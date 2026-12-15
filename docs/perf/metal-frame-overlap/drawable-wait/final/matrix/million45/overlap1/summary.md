| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 9.980 | 9.980–9.980 | n/a |
| frame p95 | 11.020 | 11.020–11.020 | n/a |
| frame p99 | 11.560 | 11.560–11.560 | n/a |
| steady frame avg | 9.990 | 9.990–9.990 | n/a |
| steady frame p95 | 11.030 | 11.030–11.030 | n/a |
| steady frame p99 | 11.560 | 11.560–11.560 | n/a |
| frame split INPUT | 0.002 | 0.002–0.002 | n/a |
| frame split UPDATE | 0.023 | 0.023–0.023 | n/a |
| frame split RENDER | 1.643 | 1.643–1.643 | n/a |
| frame split GPU | 8.968 | 8.968–8.968 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -0.651 | -0.651–-0.651 | n/a |
| GPU frame commandBufferSpans | 8.968 | 8.968–8.968 | n/a |
| GPU frame envelope | 8.968 | 8.968–8.968 | n/a |
| input_to_present mean | 14.903 | 14.903–14.903 | n/a |
| input_to_present p99 | 23.455 | 23.455–23.455 | n/a |
| cursor_to_present mean | 10.884 | 10.884–10.884 | n/a |
| cursor_to_present p99 | 13.241 | 13.241–13.241 | n/a |
| frame_start_to_submit mean | 1.808 | 1.808–1.808 | n/a |
| frame_start_to_submit p99 | 3.624 | 3.624–3.624 | n/a |
| submit_to_present mean | 9.138 | 9.138–9.138 | n/a |
| submit_to_present p99 | 10.291 | 10.291–10.291 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 9.992 | 11.027 | 11.559 | 11.728 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.60 | 0.60–0.60 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 58.310 (0.000) | 58515 / 0 (299) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | 0.0003 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 45.533 | 45.533–45.533 | 46 | 13643.0 |
| bufferStagedBytes | 1956549.973 | 1956549.973–1956549.973 | 2129116 | 574303844.0 |
| bufferFullReplacements | 32.133 | 32.133–32.133 | 35 | 9626.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 5.000 | 5.000–5.000 | 5 | 1500.0 |
| draws | 11.000 | 11.000–11.000 | 11 | 3300.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 755.4 | 755.4–755.4 |
