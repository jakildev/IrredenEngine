| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 12.460 | 12.460–12.460 | n/a |
| frame p95 | 13.440 | 13.440–13.440 | n/a |
| frame p99 | 14.020 | 14.020–14.020 | n/a |
| steady frame avg | 12.460 | 12.460–12.460 | n/a |
| steady frame p95 | 13.460 | 13.460–13.460 | n/a |
| steady frame p99 | 14.020 | 14.020–14.020 | n/a |
| frame split INPUT | 0.007 | 0.007–0.007 | n/a |
| frame split UPDATE | 0.065 | 0.065–0.065 | n/a |
| frame split RENDER | 1.928 | 1.928–1.928 | n/a |
| frame split GPU | 11.176 | 11.176–11.176 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -0.719 | -0.719–-0.719 | n/a |
| GPU frame commandBufferSpans | 11.176 | 11.176–11.176 | n/a |
| GPU frame envelope | 11.176 | 11.176–11.176 | n/a |
| input_to_present mean | 16.725 | 16.725–16.725 | n/a |
| input_to_present p99 | 27.654 | 27.654–27.654 | n/a |
| cursor_to_present mean | 13.452 | 13.452–13.452 | n/a |
| cursor_to_present p99 | 15.306 | 15.306–15.306 | n/a |
| frame_start_to_submit mean | 2.255 | 2.255–2.255 | n/a |
| frame_start_to_submit p99 | 3.739 | 3.739–3.739 | n/a |
| submit_to_present mean | 11.390 | 11.390–11.390 | n/a |
| submit_to_present p99 | 12.268 | 12.268–12.268 | n/a |
| presented_drawable_wait mean | 0.062 | 0.062–0.062 | n/a |
| presented_drawable_wait p99 | 0.111 | 0.111–0.111 | n/a |
| frame_cpu_work mean | 2.193 | 2.193–2.193 | n/a |
| frame_cpu_work p99 | 3.656 | 3.656–3.656 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 12.458 | 13.457 | 14.023 | 14.319 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.70 | 0.70–0.70 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | 0.0005 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 6.876 | 6.876–6.876 | 8 | 2045.0 |
| bufferStagedBytes | 1541725.653 | 1541725.653–1541725.653 | 2128572 | 451223404.0 |
| bufferFullReplacements | 15.076 | 15.076–15.076 | 19 | 4497.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 361.7 | 361.7–361.7 |
