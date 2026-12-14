| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 11.470 | 11.470–11.470 | n/a |
| frame p95 | 11.680 | 11.680–11.680 | n/a |
| frame p99 | 11.790 | 11.790–11.790 | n/a |
| steady frame avg | 11.470 | 11.470–11.470 | n/a |
| steady frame p95 | 11.690 | 11.690–11.690 | n/a |
| steady frame p99 | 11.790 | 11.790–11.790 | n/a |
| frame split INPUT | 0.001 | 0.001–0.001 | n/a |
| frame split UPDATE | 0.011 | 0.011–0.011 | n/a |
| frame split RENDER | 0.369 | 0.369–0.369 | n/a |
| frame split GPU | 11.047 | 11.047–11.047 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 0.038 | 0.038–0.038 | n/a |
| GPU frame commandBufferSpans | 11.047 | 11.047–11.047 | n/a |
| GPU frame envelope | 11.047 | 11.047–11.047 | n/a |
| input_to_present mean | 15.086 | 15.086–15.086 | n/a |
| input_to_present p99 | 23.445 | 23.445–23.445 | n/a |
| cursor_to_present mean | 11.496 | 11.496–11.496 | n/a |
| cursor_to_present p99 | 11.858 | 11.858–11.858 | n/a |
| frame_start_to_submit mean | 0.454 | 0.454–0.454 | n/a |
| frame_start_to_submit p99 | 0.791 | 0.791–0.791 | n/a |
| submit_to_present mean | 11.116 | 11.116–11.116 | n/a |
| submit_to_present p99 | 11.440 | 11.440–11.440 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 11.472 | 11.689 | 11.790 | 11.825 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.70 | 0.70–0.70 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | 0.0003 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 5.916 | 5.916–5.916 | 8 | 1778.0 |
| bufferStagedBytes | 718721.636 | 718721.636–718721.636 | 2128572 | 217734496.0 |
| bufferFullReplacements | 14.276 | 14.276–14.276 | 19 | 4289.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 334.1 | 334.1–334.1 |
