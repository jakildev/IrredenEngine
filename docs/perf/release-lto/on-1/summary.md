| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 16.334 | 16.150–16.390 | 16.432 |
| frame p95 | 19.172 | 18.800–19.900 | 19.603 |
| frame p99 | 43.432 | 34.240–49.000 | 48.945 |
| steady frame avg | 14.348 | 14.260–14.390 | 14.399 |
| steady frame p95 | 15.150 | 15.080–15.250 | 15.209 |
| steady frame p99 | 15.406 | 15.350–15.560 | 15.490 |
| frame split INPUT | 0.000 | 0.000–0.000 | 0.000 |
| frame split UPDATE | 3.603 | 3.497–3.682 | 3.674 |
| frame split RENDER | 3.858 | 3.835–3.890 | 3.885 |
| frame split GPU | 10.998 | 10.919–11.107 | 11.063 |
| frame split Pacing | 0.004 | 0.003–0.005 | 0.005 |
| frame split Remainder | -2.129 | -2.178–-2.100 | -2.099 |
| GPU frame commandBufferSpans | 10.998 | 10.919–11.107 | 11.063 |
| GPU frame envelope | 10.998 | 10.919–11.107 | 11.063 |
| input_to_present mean | 20.242 | 20.186–20.338 | 20.298 |
| input_to_present p99 | 29.791 | 29.733–29.935 | 29.873 |
| cursor_to_present mean | 14.956 | 14.911–14.981 | 14.983 |
| cursor_to_present p99 | 15.437 | 15.217–15.670 | 15.600 |
| frame_start_to_submit mean | 7.067 | 6.939–7.217 | 7.164 |
| frame_start_to_submit p99 | 8.134 | 8.032–8.287 | 8.252 |
| submit_to_present mean | 11.156 | 11.126–11.182 | 11.178 |
| submit_to_present p99 | 11.541 | 11.497–11.596 | 11.581 |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 1125 | 14.348 | 15.168 | 15.441 | 15.973 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.90 | 0.90–0.90 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |
| 2 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |
| 3 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |
| 4 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |
| 5 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 4=37 5=25 6=32 7=32 8=34 9=15 10=4 11=12 12=18 13=16 | 0.0004 |
| run-2 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 4=16 5=10 6=13 7=14 8=10 9=33 10=36 11=34 12=33 13=26 | 0.0005 |
| run-3 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 4=31 5=32 6=27 7=24 8=30 9=23 10=15 11=9 12=11 13=23 | 0.0005 |
| run-4 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 4=14 5=21 6=24 7=20 8=25 9=27 10=23 11=31 12=21 13=19 | 0.0005 |
| run-5 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 4=12 5=16 6=9 7=13 8=14 9=29 10=32 11=31 12=31 13=38 | 0.0008 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 3 | 5.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 41943040 | 62914560.0 |
| bufferStagedPatches | 6.418 | 6.413–6.440 | 9 | 1914.6 |
| bufferStagedBytes | 16290585.895 | 16286556.747–16305755.858 | 36140776 | 4898730432.0 |
| bufferStagedGpuCopies | 10.024 | 10.009–10.044 | 14 | 2743.6 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 13.806 | 13.778–13.831 | 19 | 4115.2 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 332.3 | 332.3–332.3 |
