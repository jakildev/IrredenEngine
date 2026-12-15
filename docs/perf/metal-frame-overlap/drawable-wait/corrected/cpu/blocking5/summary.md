| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 13.520 | 13.520–13.520 | n/a |
| frame p95 | 17.590 | 17.590–17.590 | n/a |
| frame p99 | 38.510 | 38.510–38.510 | n/a |
| steady frame avg | 13.050 | 13.050–13.050 | n/a |
| steady frame p95 | 17.400 | 17.400–17.400 | n/a |
| steady frame p99 | 19.270 | 19.270–19.270 | n/a |
| frame split INPUT | 0.001 | 0.001–0.001 | n/a |
| frame split UPDATE | 5.566 | 5.566–5.566 | n/a |
| frame split RENDER | 3.573 | 3.573–3.573 | n/a |
| frame split GPU | 3.081 | 3.081–3.081 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 1.297 | 1.297–1.297 | n/a |
| GPU frame commandBufferSpans | 3.081 | 3.081–3.081 | n/a |
| GPU frame envelope | 3.081 | 3.081–3.081 | n/a |
| input_to_present mean | 15.822 | 15.822–15.822 | n/a |
| input_to_present p99 | 24.663 | 24.663–24.663 | n/a |
| cursor_to_present mean | 7.535 | 7.535–7.535 | n/a |
| cursor_to_present p99 | 11.973 | 11.973–11.973 | n/a |
| frame_start_to_submit mean | 9.451 | 9.451–9.451 | n/a |
| frame_start_to_submit p99 | 11.229 | 11.229–11.229 | n/a |
| submit_to_present mean | 3.470 | 3.470–3.470 | n/a |
| submit_to_present p99 | 8.016 | 8.016–8.016 | n/a |
| presented_drawable_wait mean | 0.507 | 0.507–0.507 | n/a |
| presented_drawable_wait p99 | 3.436 | 3.436–3.436 | n/a |
| frame_cpu_work mean | 8.944 | 8.944–8.944 | n/a |
| frame_cpu_work p99 | 11.203 | 11.203–11.203 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 13.053 | 17.404 | 19.275 | 19.826 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.80 | 0.80–0.80 | 6 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | 0.0006 |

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
