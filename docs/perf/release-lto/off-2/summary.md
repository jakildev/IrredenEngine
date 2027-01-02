| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 16.460 | 16.320–16.890 | 16.691 |
| frame p95 | 18.980 | 18.850–19.120 | 19.087 |
| frame p99 | 41.950 | 35.620–48.520 | 47.990 |
| steady frame avg | 14.362 | 14.300–14.490 | 14.434 |
| steady frame p95 | 15.238 | 15.040–15.610 | 15.460 |
| steady frame p99 | 15.926 | 15.160–17.940 | 17.027 |
| frame split INPUT | 0.000 | 0.000–0.000 | 0.000 |
| frame split UPDATE | 3.639 | 3.532–3.853 | 3.758 |
| frame split RENDER | 3.881 | 3.846–3.937 | 3.919 |
| frame split GPU | 10.994 | 10.887–11.142 | 11.107 |
| frame split Pacing | 0.003 | 0.002–0.004 | 0.004 |
| frame split Remainder | -2.056 | -2.218–-1.982 | -1.966 |
| GPU frame commandBufferSpans | 10.994 | 10.887–11.142 | 11.107 |
| GPU frame envelope | 10.994 | 10.887–11.142 | 11.107 |
| input_to_present mean | 20.265 | 20.188–20.487 | 20.384 |
| input_to_present p99 | 29.852 | 29.682–30.091 | 30.039 |
| cursor_to_present mean | 14.976 | 14.941–15.051 | 15.020 |
| cursor_to_present p99 | 15.679 | 15.388–16.027 | 15.941 |
| frame_start_to_submit mean | 7.110 | 6.976–7.428 | 7.287 |
| frame_start_to_submit p99 | 8.787 | 7.902–11.293 | 10.149 |
| submit_to_present mean | 11.150 | 11.133–11.168 | 11.162 |
| submit_to_present p99 | 11.596 | 11.510–11.712 | 11.693 |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 1125 | 14.361 | 15.227 | 15.790 | 18.951 |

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
| run-1 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 4=35 5=30 6=36 7=28 8=33 9=14 10=17 11=9 12=10 13=13 | 0.0004 |
| run-2 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 4=27 5=17 6=12 7=14 8=16 9=28 10=28 11=20 12=30 13=33 | 0.0004 |
| run-3 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 4=18 5=24 6=20 7=21 8=24 9=27 10=21 11=24 12=23 13=23 | 0.0003 |
| run-4 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 4=36 5=26 6=25 7=30 8=25 9=17 10=14 11=25 12=15 13=12 | 0.0005 |
| run-5 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 4=6 5=11 6=10 7=17 8=20 9=30 10=35 11=38 12=22 13=36 | 0.0003 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 3 | 5.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 41943040 | 62914560.0 |
| bufferStagedPatches | 6.416 | 6.400–6.427 | 9 | 1914.0 |
| bufferStagedBytes | 16288656.882 | 16277767.289–16296092.587 | 36140776 | 4898299680.8 |
| bufferStagedGpuCopies | 10.027 | 9.960–10.058 | 14 | 2743.8 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 13.809 | 13.764–13.840 | 19 | 4116.8 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 332.3 | 332.3–332.3 |
