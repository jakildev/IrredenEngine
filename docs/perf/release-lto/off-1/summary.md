| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 16.298 | 16.020–16.480 | 16.475 |
| frame p95 | 18.958 | 18.860–19.120 | 19.058 |
| frame p99 | 37.960 | 26.160–46.140 | 44.981 |
| steady frame avg | 14.382 | 14.320–14.440 | 14.429 |
| steady frame p95 | 15.104 | 15.080–15.150 | 15.133 |
| steady frame p99 | 15.266 | 15.180–15.410 | 15.367 |
| frame split INPUT | 0.000 | 0.000–0.000 | 0.000 |
| frame split UPDATE | 3.512 | 3.433–3.617 | 3.581 |
| frame split RENDER | 3.854 | 3.820–3.900 | 3.882 |
| frame split GPU | 11.096 | 10.889–11.369 | 11.262 |
| frame split Pacing | 0.004 | 0.003–0.005 | 0.005 |
| frame split Remainder | -2.169 | -2.289–-2.045 | -2.071 |
| GPU frame commandBufferSpans | 11.096 | 10.889–11.369 | 11.262 |
| GPU frame envelope | 11.096 | 10.889–11.369 | 11.262 |
| input_to_present mean | 20.205 | 20.180–20.233 | 20.224 |
| input_to_present p99 | 29.903 | 29.830–29.991 | 29.959 |
| cursor_to_present mean | 15.008 | 14.975–15.033 | 15.029 |
| cursor_to_present p99 | 15.564 | 15.533–15.627 | 15.602 |
| frame_start_to_submit mean | 6.993 | 6.945–7.053 | 7.035 |
| frame_start_to_submit p99 | 7.876 | 7.730–8.087 | 8.030 |
| submit_to_present mean | 11.223 | 11.185–11.248 | 11.251 |
| submit_to_present p99 | 11.814 | 11.776–11.830 | 11.834 |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 1125 | 14.383 | 15.106 | 15.306 | 16.674 |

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
| run-1 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 4=13 5=17 6=18 7=19 8=20 9=22 10=31 11=24 12=28 13=33 | 0.0012 |
| run-2 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 4=21 5=34 6=31 7=26 8=30 9=13 10=12 11=24 12=12 13=22 | 0.0004 |
| run-3 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 4=31 5=31 6=34 7=30 8=30 9=10 10=14 11=14 12=17 13=14 | 0.0003 |
| run-4 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 4=31 5=41 6=27 7=31 8=21 9=18 10=18 11=12 12=15 13=11 | 0.0003 |
| run-5 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 4=11 5=13 6=14 7=13 8=13 9=29 10=31 11=34 12=32 13=35 | 0.0004 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 3 | 5.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 41943040 | 62914560.0 |
| bufferStagedPatches | 6.405 | 6.391–6.427 | 9 | 1911.4 |
| bufferStagedBytes | 16284730.069 | 16277370.151–16295983.360 | 36140776 | 4897444971.2 |
| bufferStagedGpuCopies | 10.020 | 9.991–10.058 | 14 | 2739.4 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 13.707 | 13.573–13.818 | 19 | 4090.4 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 331.7 | 329.1–332.3 |
