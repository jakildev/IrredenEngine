| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 11.910 | 11.910–11.910 | n/a |
| frame p95 | 12.990 | 12.990–12.990 | n/a |
| frame p99 | 13.530 | 13.530–13.530 | n/a |
| steady frame avg | 12.060 | 12.060–12.060 | n/a |
| steady frame p95 | 13.040 | 13.040–13.040 | n/a |
| steady frame p99 | 13.530 | 13.530–13.530 | n/a |
| frame split INPUT | 0.003 | 0.003–0.003 | n/a |
| frame split UPDATE | 0.035 | 0.035–0.035 | n/a |
| frame split RENDER | 1.221 | 1.221–1.221 | n/a |
| frame split GPU | 11.059 | 11.059–11.059 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -0.411 | -0.411–-0.411 | n/a |
| GPU frame commandBufferSpans | 11.059 | 11.059–11.059 | n/a |
| GPU frame envelope | 11.059 | 11.059–11.059 | n/a |
| input_to_present mean | 16.146 | 16.146–16.146 | n/a |
| input_to_present p99 | 27.119 | 27.119–27.119 | n/a |
| cursor_to_present mean | 12.758 | 12.758–12.758 | n/a |
| cursor_to_present p99 | 14.811 | 14.811–14.811 | n/a |
| frame_start_to_submit mean | 1.672 | 1.672–1.672 | n/a |
| frame_start_to_submit p99 | 3.429 | 3.429–3.429 | n/a |
| submit_to_present mean | 11.210 | 11.210–11.210 | n/a |
| submit_to_present p99 | 12.016 | 12.016–12.016 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 12.058 | 13.037 | 13.528 | 18.742 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.70 | 0.70–0.70 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | 0.0002 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 6.676 | 6.676–6.676 | 8 | 1949.0 |
| bufferStagedBytes | 1345781.600 | 1345781.600–1345781.600 | 2128572 | 356757076.0 |
| bufferFullReplacements | 14.947 | 14.947–14.947 | 19 | 4452.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 334.1 | 334.1–334.1 |
