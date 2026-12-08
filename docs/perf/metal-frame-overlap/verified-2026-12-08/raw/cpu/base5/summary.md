| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 16.410 | 16.410–16.410 | n/a |
| frame p95 | 27.040 | 27.040–27.040 | n/a |
| frame p99 | 44.460 | 44.460–44.460 | n/a |
| steady frame avg | 16.300 | 16.300–16.300 | n/a |
| steady frame p95 | 24.570 | 24.570–24.570 | n/a |
| steady frame p99 | 27.860 | 27.860–27.860 | n/a |
| frame split INPUT | 0.002 | 0.002–0.002 | n/a |
| frame split UPDATE | 8.069 | 8.069–8.069 | n/a |
| frame split RENDER | 3.602 | 3.602–3.602 | n/a |
| frame split GPU | 3.739 | 3.739–3.739 | n/a |
| frame split Pacing | 0.131 | 0.131–0.131 | n/a |
| frame split Remainder | 0.864 | 0.864–0.864 | n/a |
| GPU frame commandBufferSpans | 3.739 | 3.739–3.739 | n/a |
| GPU frame envelope | 3.739 | 3.739–3.739 | n/a |
| input_to_present mean | 16.753 | 16.753–16.753 | n/a |
| input_to_present p99 | 22.376 | 22.376–22.376 | n/a |
| cursor_to_present mean | 8.045 | 8.045–8.045 | n/a |
| cursor_to_present p99 | 12.172 | 12.172–12.172 | n/a |
| frame_start_to_submit mean | 11.618 | 11.618–11.618 | n/a |
| frame_start_to_submit p99 | 20.423 | 20.423–20.423 | n/a |
| submit_to_present mean | 4.459 | 4.459–4.459 | n/a |
| submit_to_present p99 | 8.398 | 8.398–8.398 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 16.305 | 24.572 | 27.858 | 29.715 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.00 | 1.00–1.00 | 6 |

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
| sampled at each frame end | 186.4 | 186.4–186.4 |
