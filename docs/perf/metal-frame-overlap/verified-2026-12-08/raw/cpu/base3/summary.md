| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 14.640 | 14.640–14.640 | n/a |
| frame p95 | 16.880 | 16.880–16.880 | n/a |
| frame p99 | 45.580 | 45.580–45.580 | n/a |
| steady frame avg | 13.870 | 13.870–13.870 | n/a |
| steady frame p95 | 16.120 | 16.120–16.120 | n/a |
| steady frame p99 | 18.760 | 18.760–18.760 | n/a |
| frame split INPUT | 0.002 | 0.002–0.002 | n/a |
| frame split UPDATE | 6.974 | 6.974–6.974 | n/a |
| frame split RENDER | 3.496 | 3.496–3.496 | n/a |
| frame split GPU | 2.883 | 2.883–2.883 | n/a |
| frame split Pacing | 0.323 | 0.323–0.323 | n/a |
| frame split Remainder | 0.957 | 0.957–0.957 | n/a |
| GPU frame commandBufferSpans | 2.883 | 2.883–2.883 | n/a |
| GPU frame envelope | 2.883 | 2.883–2.883 | n/a |
| input_to_present mean | 15.827 | 15.827–15.827 | n/a |
| input_to_present p99 | 22.347 | 22.347–22.347 | n/a |
| cursor_to_present mean | 6.771 | 6.771–6.771 | n/a |
| cursor_to_present p99 | 10.702 | 10.702–10.702 | n/a |
| frame_start_to_submit mean | 10.060 | 10.060–10.060 | n/a |
| frame_start_to_submit p99 | 11.977 | 11.977–11.977 | n/a |
| submit_to_present mean | 3.315 | 3.315–3.315 | n/a |
| submit_to_present p99 | 7.245 | 7.245–7.245 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 13.871 | 16.120 | 18.764 | 19.708 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.90 | 0.90–0.90 | 6 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | 0.0008 |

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
