| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 13.990 | 13.990–13.990 | n/a |
| frame p95 | 19.060 | 19.060–19.060 | n/a |
| frame p99 | 31.620 | 31.620–31.620 | n/a |
| steady frame avg | 13.670 | 13.670–13.670 | n/a |
| steady frame p95 | 19.030 | 19.030–19.030 | n/a |
| steady frame p99 | 20.010 | 20.010–20.010 | n/a |
| frame split INPUT | 0.002 | 0.002–0.002 | n/a |
| frame split UPDATE | 5.987 | 5.987–5.987 | n/a |
| frame split RENDER | 3.587 | 3.587–3.587 | n/a |
| frame split GPU | 3.194 | 3.194–3.194 | n/a |
| frame split Pacing | 0.297 | 0.297–0.297 | n/a |
| frame split Remainder | 0.921 | 0.921–0.921 | n/a |
| GPU frame commandBufferSpans | 3.194 | 3.194–3.194 | n/a |
| GPU frame envelope | 3.194 | 3.194–3.194 | n/a |
| input_to_present mean | 15.831 | 15.831–15.831 | n/a |
| input_to_present p99 | 22.606 | 22.606–22.606 | n/a |
| cursor_to_present mean | 7.366 | 7.366–7.366 | n/a |
| cursor_to_present p99 | 11.656 | 11.656–11.656 | n/a |
| frame_start_to_submit mean | 9.455 | 9.455–9.455 | n/a |
| frame_start_to_submit p99 | 14.535 | 14.535–14.535 | n/a |
| submit_to_present mean | 3.788 | 3.788–3.788 | n/a |
| submit_to_present p99 | 8.005 | 8.005–8.005 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 13.668 | 19.035 | 20.007 | 25.782 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.80 | 0.80–0.80 | 6 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | 0.0005 |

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
| sampled at each frame end | 186.0 | 186.0–186.0 |
