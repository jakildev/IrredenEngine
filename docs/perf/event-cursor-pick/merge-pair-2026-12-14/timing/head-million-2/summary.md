| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 11.460 | 11.460–11.460 | n/a |
| frame p95 | 11.610 | 11.610–11.610 | n/a |
| frame p99 | 12.000 | 12.000–12.000 | n/a |
| steady frame avg | 11.460 | 11.460–11.460 | n/a |
| steady frame p95 | 11.540 | 11.540–11.540 | n/a |
| steady frame p99 | 11.600 | 11.600–11.600 | n/a |
| frame split INPUT | 0.001 | 0.001–0.001 | n/a |
| frame split UPDATE | 0.010 | 0.010–0.010 | n/a |
| frame split RENDER | 0.372 | 0.372–0.372 | n/a |
| frame split GPU | 11.058 | 11.058–11.058 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 0.024 | 0.024–0.024 | n/a |
| GPU frame commandBufferSpans | 11.058 | 11.058–11.058 | n/a |
| GPU frame envelope | 11.058 | 11.058–11.058 | n/a |
| input_to_present mean | 15.070 | 15.070–15.070 | n/a |
| input_to_present p99 | 23.158 | 23.158–23.158 | n/a |
| cursor_to_present mean | 11.487 | 11.487–11.487 | n/a |
| cursor_to_present p99 | 11.786 | 11.786–11.786 | n/a |
| frame_start_to_submit mean | 0.419 | 0.419–0.419 | n/a |
| frame_start_to_submit p99 | 0.581 | 0.581–0.581 | n/a |
| submit_to_present mean | 11.128 | 11.128–11.128 | n/a |
| submit_to_present p99 | 11.440 | 11.440–11.440 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 11.457 | 11.539 | 11.604 | 11.752 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.70 | 0.70–0.70 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | 0.0001 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 6.071 | 6.071–6.071 | 8 | 1838.0 |
| bufferStagedBytes | 794607.307 | 794607.307–794607.307 | 2128572 | 257924504.0 |
| bufferFullReplacements | 14.511 | 14.511–14.511 | 19 | 4373.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 334.1 | 334.1–334.1 |
