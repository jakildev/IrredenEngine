| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 12.090 | 12.090–12.090 | n/a |
| frame p95 | 13.280 | 13.280–13.280 | n/a |
| frame p99 | 13.600 | 13.600–13.600 | n/a |
| steady frame avg | 12.260 | 12.260–12.260 | n/a |
| steady frame p95 | 13.390 | 13.390–13.390 | n/a |
| steady frame p99 | 13.600 | 13.600–13.600 | n/a |
| frame split INPUT | 0.004 | 0.004–0.004 | n/a |
| frame split UPDATE | 0.044 | 0.044–0.044 | n/a |
| frame split RENDER | 1.240 | 1.240–1.240 | n/a |
| frame split GPU | 11.174 | 11.174–11.174 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -0.368 | -0.368–-0.368 | n/a |
| GPU frame commandBufferSpans | 11.174 | 11.174–11.174 | n/a |
| GPU frame envelope | 11.174 | 11.174–11.174 | n/a |
| input_to_present mean | 16.249 | 16.249–16.249 | n/a |
| input_to_present p99 | 27.554 | 27.554–27.554 | n/a |
| cursor_to_present mean | 12.970 | 12.970–12.970 | n/a |
| cursor_to_present p99 | 15.040 | 15.040–15.040 | n/a |
| frame_start_to_submit mean | 1.793 | 1.793–1.793 | n/a |
| frame_start_to_submit p99 | 3.284 | 3.284–3.284 | n/a |
| submit_to_present mean | 11.350 | 11.350–11.350 | n/a |
| submit_to_present p99 | 12.170 | 12.170–12.170 | n/a |
| presented_drawable_wait mean | 0.051 | 0.051–0.051 | n/a |
| presented_drawable_wait p99 | 0.120 | 0.120–0.120 | n/a |
| frame_cpu_work mean | 1.742 | 1.742–1.742 | n/a |
| frame_cpu_work p99 | 3.218 | 3.218–3.218 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 12.264 | 13.386 | 13.604 | 14.097 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.70 | 0.70–0.70 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | 0.0004 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 6.360 | 6.360–6.360 | 8 | 1861.0 |
| bufferStagedBytes | 1120486.151 | 1120486.151–1120486.151 | 2128572 | 295470364.0 |
| bufferFullReplacements | 14.467 | 14.467–14.467 | 19 | 4301.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 361.7 | 361.7–361.7 |
