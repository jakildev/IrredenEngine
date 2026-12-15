| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 13.660 | 13.660–13.660 | n/a |
| frame p95 | 17.770 | 17.770–17.770 | n/a |
| frame p99 | 40.810 | 40.810–40.810 | n/a |
| steady frame avg | 13.010 | 13.010–13.010 | n/a |
| steady frame p95 | 16.730 | 16.730–16.730 | n/a |
| steady frame p99 | 18.820 | 18.820–18.820 | n/a |
| frame split INPUT | 0.002 | 0.002–0.002 | n/a |
| frame split UPDATE | 5.672 | 5.672–5.672 | n/a |
| frame split RENDER | 3.597 | 3.597–3.597 | n/a |
| frame split GPU | 3.082 | 3.082–3.082 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 1.308 | 1.308–1.308 | n/a |
| GPU frame commandBufferSpans | 3.082 | 3.082–3.082 | n/a |
| GPU frame envelope | 3.082 | 3.082–3.082 | n/a |
| input_to_present mean | 15.763 | 15.763–15.763 | n/a |
| input_to_present p99 | 23.717 | 23.717–23.717 | n/a |
| cursor_to_present mean | 7.490 | 7.490–7.490 | n/a |
| cursor_to_present p99 | 11.425 | 11.425–11.425 | n/a |
| frame_start_to_submit mean | 9.492 | 9.492–9.492 | n/a |
| frame_start_to_submit p99 | 11.118 | 11.118–11.118 | n/a |
| submit_to_present mean | 3.383 | 3.383–3.383 | n/a |
| submit_to_present p99 | 7.773 | 7.773–7.773 | n/a |
| presented_drawable_wait mean | 0.534 | 0.534–0.534 | n/a |
| presented_drawable_wait p99 | 3.448 | 3.448–3.448 | n/a |
| frame_cpu_work mean | 8.959 | 8.959–8.959 | n/a |
| frame_cpu_work p99 | 11.093 | 11.093–11.093 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 13.010 | 16.735 | 18.821 | 19.075 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.80 | 0.80–0.80 | 6 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | 0.0004 |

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
