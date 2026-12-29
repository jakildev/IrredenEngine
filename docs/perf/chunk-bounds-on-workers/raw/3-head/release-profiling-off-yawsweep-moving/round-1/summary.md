| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 15.250 | 15.250–15.250 | n/a |
| frame p95 | 21.060 | 21.060–21.060 | n/a |
| frame p99 | 36.240 | 36.240–36.240 | n/a |
| steady frame avg | 13.640 | 13.640–13.640 | n/a |
| steady frame p95 | 20.750 | 20.750–20.750 | n/a |
| steady frame p99 | 32.350 | 32.350–32.350 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 3.939 | 3.939–3.939 | n/a |
| frame split RENDER | 4.512 | 4.512–4.512 | n/a |
| frame split GPU | 8.640 | 8.640–8.640 | n/a |
| frame split Pacing | 0.002 | 0.002–0.002 | n/a |
| frame split Remainder | -1.843 | -1.843–-1.843 | n/a |
| GPU frame commandBufferSpans | 8.640 | 8.640–8.640 | n/a |
| GPU frame envelope | 8.640 | 8.640–8.640 | n/a |
| input_to_present mean | 19.900 | 19.900–19.900 | n/a |
| input_to_present p99 | 29.112 | 29.112–29.112 | n/a |
| cursor_to_present mean | 13.531 | 13.531–13.531 | n/a |
| cursor_to_present p99 | 17.337 | 17.337–17.337 | n/a |
| frame_start_to_submit mean | 8.237 | 8.237–8.237 | n/a |
| frame_start_to_submit p99 | 18.986 | 18.986–18.986 | n/a |
| submit_to_present mean | 9.120 | 9.120–9.120 | n/a |
| submit_to_present p99 | 12.330 | 12.330–12.330 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 13.641 | 20.753 | 32.352 | 36.244 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.90 | 0.90–0.90 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (358.800) | 89900 / 0 (295) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 4=22 5=22 6=32 7=17 8=24 9=13 10=39 11=14 12=18 13=24 | 0.0003 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 3 | 6.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 41943040 | 67108864.0 |
| bufferStagedPatches | 44.138 | 44.138–44.138 | 47 | 13211.0 |
| bufferStagedBytes | 16383260.036 | 16383260.036–16383260.036 | 36140776 | 4895982488.0 |
| bufferStagedGpuCopies | 45.324 | 45.324–45.324 | 60 | 13745.0 |
| bufferStagedIndexBytes | 444352.284 | 444352.284–444352.284 | 3916032 | 211468544.0 |
| bufferFullReplacements | 29.036 | 29.036–29.036 | 35 | 8647.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 4.973 | 4.973–4.973 | 5 | 1492.0 |
| draws | 10.907 | 10.907–10.907 | 11 | 3272.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 766.6 | 766.6–766.6 |
