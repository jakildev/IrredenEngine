| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 16.190 | 16.190–16.190 | n/a |
| frame p95 | 19.750 | 19.750–19.750 | n/a |
| frame p99 | 28.560 | 28.560–28.560 | n/a |
| steady frame avg | 16.250 | 16.250–16.250 | n/a |
| steady frame p95 | 19.560 | 19.560–19.560 | n/a |
| steady frame p99 | 26.530 | 26.530–26.530 | n/a |
| frame split INPUT | 0.002 | 0.002–0.002 | n/a |
| frame split UPDATE | 6.868 | 6.868–6.868 | n/a |
| frame split RENDER | 3.675 | 3.675–3.675 | n/a |
| frame split GPU | 4.824 | 4.824–4.824 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 0.824 | 0.824–0.824 | n/a |
| GPU frame commandBufferSpans | 4.824 | 4.824–4.824 | n/a |
| GPU frame envelope | 4.824 | 4.824–4.824 | n/a |
| input_to_present mean | 16.659 | 16.659–16.659 | n/a |
| input_to_present p99 | 24.560 | 24.560–24.560 | n/a |
| cursor_to_present mean | 9.229 | 9.229–9.229 | n/a |
| cursor_to_present p99 | 12.589 | 12.589–12.589 | n/a |
| frame_start_to_submit mean | 10.664 | 10.664–10.664 | n/a |
| frame_start_to_submit p99 | 18.199 | 18.199–18.199 | n/a |
| submit_to_present mean | 5.475 | 5.475–5.475 | n/a |
| submit_to_present p99 | 8.806 | 8.806–8.806 | n/a |
| presented_drawable_wait mean | 0.091 | 0.091–0.091 | n/a |
| presented_drawable_wait p99 | 2.272 | 2.272–2.272 | n/a |
| frame_cpu_work mean | 10.573 | 10.573–10.573 | n/a |
| frame_cpu_work p99 | 18.171 | 18.171–18.171 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 16.252 | 19.556 | 26.531 | 27.293 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.00 | 1.00–1.00 | 5 |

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
