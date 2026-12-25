| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 28.380 | 28.380–28.380 | n/a |
| frame p95 | 32.500 | 32.500–32.500 | n/a |
| frame p99 | 44.640 | 44.640–44.640 | n/a |
| steady frame avg | 26.720 | 26.720–26.720 | n/a |
| steady frame p95 | 31.390 | 31.390–31.390 | n/a |
| steady frame p99 | 33.150 | 33.150–33.150 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 9.718 | 9.718–9.718 | n/a |
| frame split RENDER | 5.869 | 5.869–5.869 | n/a |
| frame split GPU | 11.276 | 11.276–11.276 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 1.522 | 1.522–1.522 | n/a |
| GPU frame commandBufferSpans | 11.276 | 11.276–11.276 | n/a |
| GPU frame envelope | 11.276 | 11.276–11.276 | n/a |
| input_to_present mean | 23.026 | 23.026–23.026 | n/a |
| input_to_present p99 | 25.806 | 25.806–25.806 | n/a |
| cursor_to_present mean | 17.425 | 17.425–17.425 | n/a |
| cursor_to_present p99 | 18.872 | 18.872–18.872 | n/a |
| frame_start_to_submit mean | 14.902 | 14.902–14.902 | n/a |
| frame_start_to_submit p99 | 21.447 | 21.447–21.447 | n/a |
| submit_to_present mean | 11.690 | 11.690–11.690 | n/a |
| submit_to_present p99 | 12.392 | 12.392–12.392 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 26.715 | 31.392 | 33.152 | 38.985 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.70 | 1.70–1.70 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | 0.00% (0-3) | 4=37 5=43 6=46 7=50 8=46 12=2 13=1 | 0.0005 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 3 | 5.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 41943040 | 62914560.0 |
| bufferStagedPatches | 6.000 | 6.000–6.000 | 9 | 1803.0 |
| bufferStagedBytes | 15997390.507 | 15997390.507–15997390.507 | 36140776 | 4819885480.0 |
| bufferStagedGpuCopies | 9.462 | 9.462–9.462 | 12 | 2683.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 13.000 | 13.000–13.000 | 13 | 3900.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 335.6 | 335.6–335.6 |
