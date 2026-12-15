| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 12.470 | 12.470–12.470 | n/a |
| frame p95 | 13.350 | 13.350–13.350 | n/a |
| frame p99 | 14.250 | 14.250–14.250 | n/a |
| steady frame avg | 12.500 | 12.500–12.500 | n/a |
| steady frame p95 | 13.330 | 13.330–13.330 | n/a |
| steady frame p99 | 13.820 | 13.820–13.820 | n/a |
| frame split INPUT | 0.007 | 0.007–0.007 | n/a |
| frame split UPDATE | 0.064 | 0.064–0.064 | n/a |
| frame split RENDER | 2.007 | 2.007–2.007 | n/a |
| frame split GPU | 11.179 | 11.179–11.179 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -0.782 | -0.782–-0.782 | n/a |
| GPU frame commandBufferSpans | 11.179 | 11.179–11.179 | n/a |
| GPU frame envelope | 11.179 | 11.179–11.179 | n/a |
| input_to_present mean | 16.736 | 16.736–16.736 | n/a |
| input_to_present p99 | 27.668 | 27.668–27.668 | n/a |
| cursor_to_present mean | 13.533 | 13.533–13.533 | n/a |
| cursor_to_present p99 | 15.365 | 15.365–15.365 | n/a |
| frame_start_to_submit mean | 2.326 | 2.326–2.326 | n/a |
| frame_start_to_submit p99 | 3.636 | 3.636–3.636 | n/a |
| submit_to_present mean | 11.397 | 11.397–11.397 | n/a |
| submit_to_present p99 | 12.201 | 12.201–12.201 | n/a |
| presented_drawable_wait mean | 0.065 | 0.065–0.065 | n/a |
| presented_drawable_wait p99 | 0.113 | 0.113–0.113 | n/a |
| frame_cpu_work mean | 2.262 | 2.262–2.262 | n/a |
| frame_cpu_work p99 | 3.571 | 3.571–3.571 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 12.495 | 13.333 | 13.816 | 17.327 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.80 | 0.80–0.80 | 1 |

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
| bufferStagedPatches | 6.818 | 6.818–6.818 | 8 | 2055.0 |
| bufferStagedBytes | 1494913.547 | 1494913.547–1494913.547 | 2128572 | 461709244.0 |
| bufferFullReplacements | 14.942 | 14.942–14.942 | 19 | 4469.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 361.7 | 361.7–361.7 |
