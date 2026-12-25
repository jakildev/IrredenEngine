| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 8.330 | 8.330–8.330 | n/a |
| frame p95 | 8.360 | 8.360–8.360 | n/a |
| frame p99 | 8.540 | 8.540–8.540 | n/a |
| steady frame avg | 8.330 | 8.330–8.330 | n/a |
| steady frame p95 | 8.370 | 8.370–8.370 | n/a |
| steady frame p99 | 8.460 | 8.460–8.460 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.014 | 0.014–0.014 | n/a |
| frame split RENDER | 0.887 | 0.887–0.887 | n/a |
| frame split GPU | 7.797 | 7.797–7.797 | n/a |
| frame split Pacing | 3.054 | 3.054–3.054 | n/a |
| frame split Remainder | -3.422 | -3.422–-3.422 | n/a |
| GPU frame commandBufferSpans | 7.797 | 7.797–7.797 | n/a |
| GPU frame envelope | 7.797 | 7.797–7.797 | n/a |
| input_to_present mean | 12.993 | 12.993–12.993 | n/a |
| input_to_present p99 | 17.929 | 17.929–17.929 | n/a |
| cursor_to_present mean | 8.818 | 8.818–8.818 | n/a |
| cursor_to_present p99 | 9.656 | 9.656–9.656 | n/a |
| frame_start_to_submit mean | 0.972 | 0.972–0.972 | n/a |
| frame_start_to_submit p99 | 1.384 | 1.384–1.384 | n/a |
| submit_to_present mean | 7.894 | 7.894–7.894 | n/a |
| submit_to_present p99 | 8.582 | 8.582–8.582 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 8.333 | 8.367 | 8.459 | 8.610 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.50 | 0.50–0.50 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 45.000 (0.000) | 51719 / 0 (299) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 4=46 5=59 6=44 7=45 8=31 | 0.0002 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 45.636 | 45.636–45.636 | 46 | 13681.0 |
| bufferStagedBytes | 2004056.658 | 2004056.658–2004056.658 | 2129116 | 597622740.0 |
| bufferStagedGpuCopies | 45.636 | 45.636–45.636 | 46 | 13681.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 32.267 | 32.267–32.267 | 35 | 9656.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 5.000 | 5.000–5.000 | 5 | 1500.0 |
| draws | 11.000 | 11.000–11.000 | 11 | 3300.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 741.2 | 741.2–741.2 |
