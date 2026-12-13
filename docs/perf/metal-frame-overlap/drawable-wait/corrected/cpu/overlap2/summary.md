| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 14.630 | 14.630–14.630 | n/a |
| frame p95 | 18.900 | 18.900–18.900 | n/a |
| frame p99 | 28.640 | 28.640–28.640 | n/a |
| steady frame avg | 14.320 | 14.320–14.320 | n/a |
| steady frame p95 | 18.890 | 18.890–18.890 | n/a |
| steady frame p99 | 25.510 | 25.510–25.510 | n/a |
| frame split INPUT | 0.002 | 0.002–0.002 | n/a |
| frame split UPDATE | 6.240 | 6.240–6.240 | n/a |
| frame split RENDER | 3.636 | 3.636–3.636 | n/a |
| frame split GPU | 3.655 | 3.655–3.655 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 1.100 | 1.100–1.100 | n/a |
| GPU frame commandBufferSpans | 3.655 | 3.655–3.655 | n/a |
| GPU frame envelope | 3.655 | 3.655–3.655 | n/a |
| input_to_present mean | 16.222 | 16.222–16.222 | n/a |
| input_to_present p99 | 23.340 | 23.340–23.340 | n/a |
| cursor_to_present mean | 8.070 | 8.070–8.070 | n/a |
| cursor_to_present p99 | 12.080 | 12.080–12.080 | n/a |
| frame_start_to_submit mean | 10.132 | 10.132–10.132 | n/a |
| frame_start_to_submit p99 | 18.180 | 18.180–18.180 | n/a |
| submit_to_present mean | 4.049 | 4.049–4.049 | n/a |
| submit_to_present p99 | 8.355 | 8.355–8.355 | n/a |
| presented_drawable_wait mean | 0.398 | 0.398–0.398 | n/a |
| presented_drawable_wait p99 | 3.435 | 3.435–3.435 | n/a |
| frame_cpu_work mean | 9.734 | 9.734–9.734 | n/a |
| frame_cpu_work p99 | 18.151 | 18.151–18.151 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 14.317 | 18.886 | 25.515 | 25.853 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.90 | 0.90–0.90 | 5 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | 0.0005 |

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
| sampled at each frame end | 199.9 | 199.9–199.9 |
