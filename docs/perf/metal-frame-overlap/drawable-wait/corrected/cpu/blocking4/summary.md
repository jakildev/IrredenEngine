| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 14.340 | 14.340–14.340 | n/a |
| frame p95 | 19.680 | 19.680–19.680 | n/a |
| frame p99 | 39.850 | 39.850–39.850 | n/a |
| steady frame avg | 14.070 | 14.070–14.070 | n/a |
| steady frame p95 | 19.630 | 19.630–19.630 | n/a |
| steady frame p99 | 22.300 | 22.300–22.300 | n/a |
| frame split INPUT | 0.002 | 0.002–0.002 | n/a |
| frame split UPDATE | 6.081 | 6.081–6.081 | n/a |
| frame split RENDER | 3.631 | 3.631–3.631 | n/a |
| frame split GPU | 3.510 | 3.510–3.510 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 1.118 | 1.118–1.118 | n/a |
| GPU frame commandBufferSpans | 3.510 | 3.510–3.510 | n/a |
| GPU frame envelope | 3.510 | 3.510–3.510 | n/a |
| input_to_present mean | 16.316 | 16.316–16.316 | n/a |
| input_to_present p99 | 24.636 | 24.636–24.636 | n/a |
| cursor_to_present mean | 7.965 | 7.965–7.965 | n/a |
| cursor_to_present p99 | 12.547 | 12.547–12.547 | n/a |
| frame_start_to_submit mean | 9.940 | 9.940–9.940 | n/a |
| frame_start_to_submit p99 | 18.679 | 18.679–18.679 | n/a |
| submit_to_present mean | 4.011 | 4.011–4.011 | n/a |
| submit_to_present p99 | 8.862 | 8.862–8.862 | n/a |
| presented_drawable_wait mean | 0.326 | 0.326–0.326 | n/a |
| presented_drawable_wait p99 | 2.326 | 2.326–2.326 | n/a |
| frame_cpu_work mean | 9.614 | 9.614–9.614 | n/a |
| frame_cpu_work p99 | 18.655 | 18.655–18.655 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 14.075 | 19.628 | 22.303 | 27.090 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.90 | 0.90–0.90 | 6 |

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
