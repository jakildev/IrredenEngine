| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 16.376 | 16.140–16.750 | 16.601 |
| frame p95 | 18.888 | 18.710–19.140 | 19.048 |
| frame p99 | 42.412 | 34.420–54.830 | 49.659 |
| steady frame avg | 14.356 | 14.290–14.430 | 14.404 |
| steady frame p95 | 15.198 | 15.050–15.330 | 15.301 |
| steady frame p99 | 16.300 | 15.340–19.530 | 18.026 |
| frame split INPUT | 0.000 | 0.000–0.000 | 0.000 |
| frame split UPDATE | 3.575 | 3.505–3.735 | 3.663 |
| frame split RENDER | 3.901 | 3.838–3.957 | 3.948 |
| frame split GPU | 10.969 | 10.927–11.057 | 11.017 |
| frame split Pacing | 0.004 | 0.000–0.005 | 0.006 |
| frame split Remainder | -2.073 | -2.192–-1.985 | -2.000 |
| GPU frame commandBufferSpans | 10.969 | 10.927–11.057 | 11.017 |
| GPU frame envelope | 10.969 | 10.927–11.057 | 11.017 |
| input_to_present mean | 20.265 | 20.179–20.351 | 20.325 |
| input_to_present p99 | 29.837 | 29.754–29.914 | 29.897 |
| cursor_to_present mean | 14.981 | 14.928–15.039 | 15.019 |
| cursor_to_present p99 | 15.601 | 15.412–16.133 | 15.887 |
| frame_start_to_submit mean | 7.119 | 6.987–7.234 | 7.213 |
| frame_start_to_submit p99 | 9.291 | 7.876–13.450 | 11.518 |
| submit_to_present mean | 11.136 | 11.097–11.153 | 11.157 |
| submit_to_present p99 | 11.609 | 11.533–11.859 | 11.742 |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 1125 | 14.357 | 15.195 | 15.730 | 30.890 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.92 | 0.90–1.00 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |
| 2 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |
| 3 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |
| 4 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |
| 5 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 4=13 5=23 6=23 7=25 8=20 9=28 10=25 11=26 12=21 13=21 | 0.0007 |
| run-2 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 4=32 5=36 6=27 7=30 8=31 9=12 10=15 11=7 12=26 13=9 | 0.0009 |
| run-3 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 4=38 5=40 6=30 7=32 8=21 9=15 10=9 11=16 12=14 13=10 | 0.0015 |
| run-4 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 4=13 5=11 6=13 7=14 8=14 9=36 10=24 11=39 12=32 13=29 | 0.0007 |
| run-5 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 4=37 5=21 6=27 7=31 8=29 9=15 10=21 11=7 12=16 13=21 | 0.0011 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 3 | 5.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 41943040 | 62914560.0 |
| bufferStagedPatches | 6.419 | 6.413–6.427 | 9 | 1916.4 |
| bufferStagedBytes | 16290491.232 | 16286684.178–16296019.769 | 36140776 | 4899991556.0 |
| bufferStagedGpuCopies | 10.030 | 9.982–10.062 | 14 | 2745.4 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 13.808 | 13.782–13.827 | 19 | 4120.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 332.3 | 332.3–332.3 |
