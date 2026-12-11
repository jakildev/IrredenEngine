| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 11.460 | 11.460–11.460 | n/a |
| frame p95 | 11.880 | 11.880–11.880 | n/a |
| frame p99 | 12.470 | 12.470–12.470 | n/a |
| steady frame avg | 11.460 | 11.460–11.460 | n/a |
| steady frame p95 | 11.780 | 11.780–11.780 | n/a |
| steady frame p99 | 12.310 | 12.310–12.310 | n/a |
| frame split INPUT | 0.002 | 0.002–0.002 | n/a |
| frame split UPDATE | 0.017 | 0.017–0.017 | n/a |
| frame split RENDER | 0.578 | 0.578–0.578 | n/a |
| frame split GPU | 11.008 | 11.008–11.008 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -0.142 | -0.142–-0.142 | n/a |
| GPU frame commandBufferSpans | 11.008 | 11.008–11.008 | n/a |
| GPU frame envelope | 11.008 | 11.008–11.008 | n/a |
| input_to_present mean | 15.232 | 15.232–15.232 | n/a |
| input_to_present p99 | 23.473 | 23.473–23.473 | n/a |
| cursor_to_present mean | 11.641 | 11.641–11.641 | n/a |
| cursor_to_present p99 | 12.244 | 12.244–12.244 | n/a |
| frame_start_to_submit mean | 0.625 | 0.625–0.625 | n/a |
| frame_start_to_submit p99 | 1.333 | 1.333–1.333 | n/a |
| submit_to_present mean | 11.089 | 11.089–11.089 | n/a |
| submit_to_present p99 | 11.251 | 11.251–11.251 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 11.463 | 11.780 | 12.309 | 12.529 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.70 | 0.70–0.70 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | 0.0001 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 6.644 | 6.644–6.644 | 8 | 2047.0 |
| bufferStagedBytes | 1290204.409 | 1290204.409–1290204.409 | 2128572 | 428529628.0 |
| bufferFullReplacements | 14.991 | 14.991–14.991 | 19 | 4576.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 361.7 | 361.7–361.7 |
