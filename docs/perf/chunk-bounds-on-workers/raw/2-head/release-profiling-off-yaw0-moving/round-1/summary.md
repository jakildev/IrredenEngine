| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 16.900 | 16.900–16.900 | n/a |
| frame p95 | 20.050 | 20.050–20.050 | n/a |
| frame p99 | 27.440 | 27.440–27.440 | n/a |
| steady frame avg | 15.290 | 15.290–15.290 | n/a |
| steady frame p95 | 16.040 | 16.040–16.040 | n/a |
| steady frame p99 | 16.240 | 16.240–16.240 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 4.003 | 4.003–4.003 | n/a |
| frame split RENDER | 4.265 | 4.265–4.265 | n/a |
| frame split GPU | 11.258 | 11.258–11.258 | n/a |
| frame split Pacing | 0.002 | 0.002–0.002 | n/a |
| frame split Remainder | -2.623 | -2.623–-2.623 | n/a |
| GPU frame commandBufferSpans | 11.258 | 11.258–11.258 | n/a |
| GPU frame envelope | 11.258 | 11.258–11.258 | n/a |
| input_to_present mean | 20.968 | 20.968–20.968 | n/a |
| input_to_present p99 | 31.869 | 31.869–31.869 | n/a |
| cursor_to_present mean | 15.903 | 15.903–15.903 | n/a |
| cursor_to_present p99 | 16.527 | 16.527–16.527 | n/a |
| frame_start_to_submit mean | 8.052 | 8.052–8.052 | n/a |
| frame_start_to_submit p99 | 9.122 | 9.122–9.122 | n/a |
| submit_to_present mean | 11.641 | 11.641–11.641 | n/a |
| submit_to_present p99 | 12.097 | 12.097–12.097 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 15.288 | 16.038 | 16.241 | 16.562 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.00 | 1.00–1.00 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 4=10 5=12 6=30 7=10 8=14 9=28 10=24 11=15 12=40 13=42 | 0.002 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 3 | 5.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 41943040 | 62914560.0 |
| bufferStagedPatches | 6.253 | 6.253–6.253 | 9 | 1869.0 |
| bufferStagedBytes | 16175257.831 | 16175257.831–16175257.831 | 36140776 | 4866895280.0 |
| bufferStagedGpuCopies | 9.653 | 9.653–9.653 | 14 | 2649.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 13.507 | 13.507–13.507 | 19 | 4032.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 335.6 | 335.6–335.6 |
