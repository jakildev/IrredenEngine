| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 11.740 | 11.740–11.740 | n/a |
| frame p95 | 12.900 | 12.900–12.900 | n/a |
| frame p99 | 13.600 | 13.600–13.600 | n/a |
| steady frame avg | 11.600 | 11.600–11.600 | n/a |
| steady frame p95 | 11.740 | 11.740–11.740 | n/a |
| steady frame p99 | 11.900 | 11.900–11.900 | n/a |
| frame split INPUT | 0.002 | 0.002–0.002 | n/a |
| frame split UPDATE | 0.022 | 0.022–0.022 | n/a |
| frame split RENDER | 0.667 | 0.667–0.667 | n/a |
| frame split GPU | 11.168 | 11.168–11.168 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -0.122 | -0.122–-0.122 | n/a |
| GPU frame commandBufferSpans | 11.168 | 11.168–11.168 | n/a |
| GPU frame envelope | 11.168 | 11.168–11.168 | n/a |
| input_to_present mean | 15.182 | 15.182–15.182 | n/a |
| input_to_present p99 | 23.488 | 23.488–23.488 | n/a |
| cursor_to_present mean | 11.658 | 11.658–11.658 | n/a |
| cursor_to_present p99 | 12.039 | 12.039–12.039 | n/a |
| frame_start_to_submit mean | 0.507 | 0.507–0.507 | n/a |
| frame_start_to_submit p99 | 0.763 | 0.763–0.763 | n/a |
| submit_to_present mean | 11.231 | 11.231–11.231 | n/a |
| submit_to_present p99 | 11.481 | 11.481–11.481 | n/a |
| presented_drawable_wait mean | 0.009 | 0.009–0.009 | n/a |
| presented_drawable_wait p99 | 0.021 | 0.021–0.021 | n/a |
| frame_cpu_work mean | 0.498 | 0.498–0.498 | n/a |
| frame_cpu_work p99 | 0.742 | 0.742–0.742 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 11.602 | 11.738 | 11.897 | 12.167 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.70 | 0.70–0.70 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | 0.0002 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 5.809 | 5.809–5.809 | 8 | 1839.0 |
| bufferStagedBytes | 671145.493 | 671145.493–671145.493 | 2128572 | 274467428.0 |
| bufferFullReplacements | 13.924 | 13.924–13.924 | 19 | 4322.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 361.7 | 361.7–361.7 |
