| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 13.380 | 13.380–13.380 | n/a |
| frame p95 | 15.010 | 15.010–15.010 | n/a |
| frame p99 | 33.320 | 33.320–33.320 | n/a |
| steady frame avg | 12.780 | 12.780–12.780 | n/a |
| steady frame p95 | 14.880 | 14.880–14.880 | n/a |
| steady frame p99 | 19.280 | 19.280–19.280 | n/a |
| frame split INPUT | 0.002 | 0.002–0.002 | n/a |
| frame split UPDATE | 5.749 | 5.749–5.749 | n/a |
| frame split RENDER | 3.548 | 3.548–3.548 | n/a |
| frame split GPU | 2.763 | 2.763–2.763 | n/a |
| frame split Pacing | 0.366 | 0.366–0.366 | n/a |
| frame split Remainder | 0.955 | 0.955–0.955 | n/a |
| GPU frame commandBufferSpans | 2.763 | 2.763–2.763 | n/a |
| GPU frame envelope | 2.763 | 2.763–2.763 | n/a |
| input_to_present mean | 15.486 | 15.486–15.486 | n/a |
| input_to_present p99 | 22.106 | 22.106–22.106 | n/a |
| cursor_to_present mean | 6.783 | 6.783–6.783 | n/a |
| cursor_to_present p99 | 11.890 | 11.890–11.890 | n/a |
| frame_start_to_submit mean | 9.018 | 9.018–9.018 | n/a |
| frame_start_to_submit p99 | 11.303 | 11.303–11.303 | n/a |
| submit_to_present mean | 3.251 | 3.251–3.251 | n/a |
| submit_to_present p99 | 8.423 | 8.423–8.423 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 12.782 | 14.878 | 19.277 | 19.810 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.80 | 0.80–0.80 | 6 |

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
| sampled at each frame end | 186.0 | 186.0–186.0 |
