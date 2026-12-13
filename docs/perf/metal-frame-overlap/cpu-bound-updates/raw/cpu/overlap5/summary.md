| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 10.420 | 10.420–10.420 | n/a |
| frame p95 | 11.440 | 11.440–11.440 | n/a |
| frame p99 | 17.880 | 17.880–17.880 | n/a |
| steady frame avg | 10.040 | 10.040–10.040 | n/a |
| steady frame p95 | 11.440 | 11.440–11.440 | n/a |
| steady frame p99 | 11.920 | 11.920–11.920 | n/a |
| frame split INPUT | 0.001 | 0.001–0.001 | n/a |
| frame split UPDATE | 4.508 | 4.508–4.508 | n/a |
| frame split RENDER | 3.592 | 3.592–3.592 | n/a |
| frame split GPU | 4.317 | 4.317–4.317 | n/a |
| frame split Pacing | 1.582 | 1.582–1.582 | n/a |
| frame split Remainder | -3.583 | -3.583–-3.583 | n/a |
| GPU frame commandBufferSpans | 4.317 | 4.317–4.317 | n/a |
| GPU frame envelope | 4.317 | 4.317–4.317 | n/a |
| input_to_present mean | 17.309 | 17.309–17.309 | n/a |
| input_to_present p99 | 22.591 | 22.591–22.591 | n/a |
| cursor_to_present mean | 8.663 | 8.663–8.663 | n/a |
| cursor_to_present p99 | 11.482 | 11.482–11.482 | n/a |
| frame_start_to_submit mean | 8.408 | 8.408–8.408 | n/a |
| frame_start_to_submit p99 | 11.908 | 11.908–11.908 | n/a |
| submit_to_present mean | 4.609 | 4.609–4.609 | n/a |
| submit_to_present p99 | 6.404 | 6.404–6.404 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 10.037 | 11.442 | 11.923 | 12.359 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.60 | 0.60–0.60 | 5 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.0003 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 1 | 1.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 4194304 | 4194304.0 |
| bufferStagedPatches | 4.800 | 4.800–4.800 | 6 | 1436.0 |
| bufferStagedBytes | 839015.200 | 839015.200–839015.200 | 2097316 | 247510224.0 |
| bufferFullReplacements | 17.791 | 17.791–17.791 | 22 | 5314.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 219.9 | 219.9–219.9 |
