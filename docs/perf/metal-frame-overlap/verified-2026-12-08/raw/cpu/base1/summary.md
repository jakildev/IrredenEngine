| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 14.950 | 14.950–14.950 | n/a |
| frame p95 | 19.670 | 19.670–19.670 | n/a |
| frame p99 | 43.980 | 43.980–43.980 | n/a |
| steady frame avg | 14.350 | 14.350–14.350 | n/a |
| steady frame p95 | 19.520 | 19.520–19.520 | n/a |
| steady frame p99 | 27.700 | 27.700–27.700 | n/a |
| frame split INPUT | 0.001 | 0.001–0.001 | n/a |
| frame split UPDATE | 7.287 | 7.287–7.287 | n/a |
| frame split RENDER | 3.533 | 3.533–3.533 | n/a |
| frame split GPU | 3.009 | 3.009–3.009 | n/a |
| frame split Pacing | 0.219 | 0.219–0.219 | n/a |
| frame split Remainder | 0.896 | 0.896–0.896 | n/a |
| GPU frame commandBufferSpans | 3.009 | 3.009–3.009 | n/a |
| GPU frame envelope | 3.009 | 3.009–3.009 | n/a |
| input_to_present mean | 16.211 | 16.211–16.211 | n/a |
| input_to_present p99 | 22.733 | 22.733–22.733 | n/a |
| cursor_to_present mean | 7.020 | 7.020–7.020 | n/a |
| cursor_to_present p99 | 11.259 | 11.259–11.259 | n/a |
| frame_start_to_submit mean | 10.499 | 10.499–10.499 | n/a |
| frame_start_to_submit p99 | 20.395 | 20.395–20.395 | n/a |
| submit_to_present mean | 3.513 | 3.513–3.513 | n/a |
| submit_to_present p99 | 7.494 | 7.494–7.494 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 14.353 | 19.516 | 27.698 | 28.216 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.90 | 0.90–0.90 | 6 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | 0.0002 |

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
| sampled at each frame end | 186.4 | 186.4–186.4 |
