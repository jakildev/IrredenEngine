| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 14.560 | 14.560–14.560 | n/a |
| frame p95 | 19.880 | 19.880–19.880 | n/a |
| frame p99 | 33.450 | 33.450–33.450 | n/a |
| steady frame avg | 14.430 | 14.430–14.430 | n/a |
| steady frame p95 | 19.310 | 19.310–19.310 | n/a |
| steady frame p99 | 26.080 | 26.080–26.080 | n/a |
| frame split INPUT | 0.002 | 0.002–0.002 | n/a |
| frame split UPDATE | 6.320 | 6.320–6.320 | n/a |
| frame split RENDER | 3.621 | 3.621–3.621 | n/a |
| frame split GPU | 3.464 | 3.464–3.464 | n/a |
| frame split Pacing | 0.293 | 0.293–0.293 | n/a |
| frame split Remainder | 0.863 | 0.863–0.863 | n/a |
| GPU frame commandBufferSpans | 3.464 | 3.464–3.464 | n/a |
| GPU frame envelope | 3.464 | 3.464–3.464 | n/a |
| input_to_present mean | 16.063 | 16.063–16.063 | n/a |
| input_to_present p99 | 23.201 | 23.201–23.201 | n/a |
| cursor_to_present mean | 7.734 | 7.734–7.734 | n/a |
| cursor_to_present p99 | 12.397 | 12.397–12.397 | n/a |
| frame_start_to_submit mean | 9.902 | 9.902–9.902 | n/a |
| frame_start_to_submit p99 | 18.327 | 18.327–18.327 | n/a |
| submit_to_present mean | 4.125 | 4.125–4.125 | n/a |
| submit_to_present p99 | 8.845 | 8.845–8.845 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 14.428 | 19.314 | 26.085 | 26.534 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.90 | 0.90–0.90 | 5 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | 0.0021 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 1 | 1.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 4194304 | 4194304.0 |
| bufferStagedPatches | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| bufferStagedBytes | 148.000 | 148.000–148.000 | 148 | 44400.0 |
| bufferFullReplacements | 15.000 | 15.000–15.000 | 18 | 4503.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 187.8 | 187.8–187.8 |
