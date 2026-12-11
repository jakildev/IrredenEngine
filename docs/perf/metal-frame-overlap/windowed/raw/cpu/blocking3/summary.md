| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 12.020 | 12.020–12.020 | n/a |
| frame p95 | 14.640 | 14.640–14.640 | n/a |
| frame p99 | 32.290 | 32.290–32.290 | n/a |
| steady frame avg | 11.510 | 11.510–11.510 | n/a |
| steady frame p95 | 14.370 | 14.370–14.370 | n/a |
| steady frame p99 | 18.260 | 18.260–18.260 | n/a |
| frame split INPUT | 0.001 | 0.001–0.001 | n/a |
| frame split UPDATE | 4.999 | 4.999–4.999 | n/a |
| frame split RENDER | 3.523 | 3.523–3.523 | n/a |
| frame split GPU | 2.635 | 2.635–2.635 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 0.860 | 0.860–0.860 | n/a |
| GPU frame commandBufferSpans | 2.635 | 2.635–2.635 | n/a |
| GPU frame envelope | 2.635 | 2.635–2.635 | n/a |
| input_to_present mean | 15.565 | 15.565–15.565 | n/a |
| input_to_present p99 | 21.536 | 21.536–21.536 | n/a |
| cursor_to_present mean | 6.577 | 6.577–6.577 | n/a |
| cursor_to_present p99 | 11.255 | 11.255–11.255 | n/a |
| frame_start_to_submit mean | 8.304 | 8.304–8.304 | n/a |
| frame_start_to_submit p99 | 11.007 | 11.007–11.007 | n/a |
| submit_to_present mean | 3.064 | 3.064–3.064 | n/a |
| submit_to_present p99 | 7.724 | 7.724–7.724 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 11.506 | 14.365 | 18.265 | 19.549 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.70 | 0.70–0.70 | 6 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | 0.0004 |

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
| sampled at each frame end | 213.9 | 213.9–213.9 |
