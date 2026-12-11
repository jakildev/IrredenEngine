| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 13.010 | 13.010–13.010 | n/a |
| frame p95 | 14.970 | 14.970–14.970 | n/a |
| frame p99 | 31.930 | 31.930–31.930 | n/a |
| steady frame avg | 12.400 | 12.400–12.400 | n/a |
| steady frame p95 | 14.770 | 14.770–14.770 | n/a |
| steady frame p99 | 17.670 | 17.670–17.670 | n/a |
| frame split INPUT | 0.001 | 0.001–0.001 | n/a |
| frame split UPDATE | 5.493 | 5.493–5.493 | n/a |
| frame split RENDER | 3.455 | 3.455–3.455 | n/a |
| frame split GPU | 2.759 | 2.759–2.759 | n/a |
| frame split Pacing | 0.448 | 0.448–0.448 | n/a |
| frame split Remainder | 0.858 | 0.858–0.858 | n/a |
| GPU frame commandBufferSpans | 2.759 | 2.759–2.759 | n/a |
| GPU frame envelope | 2.759 | 2.759–2.759 | n/a |
| input_to_present mean | 15.327 | 15.327–15.327 | n/a |
| input_to_present p99 | 22.380 | 22.380–22.380 | n/a |
| cursor_to_present mean | 6.571 | 6.571–6.571 | n/a |
| cursor_to_present p99 | 10.593 | 10.593–10.593 | n/a |
| frame_start_to_submit mean | 8.633 | 8.633–8.633 | n/a |
| frame_start_to_submit p99 | 10.826 | 10.826–10.826 | n/a |
| submit_to_present mean | 3.155 | 3.155–3.155 | n/a |
| submit_to_present p99 | 7.146 | 7.146–7.146 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 12.398 | 14.767 | 17.667 | 18.958 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.80 | 0.80–0.80 | 5 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | 0.0003 |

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
| sampled at each frame end | 188.2 | 188.2–188.2 |
